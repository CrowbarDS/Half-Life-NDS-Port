#include "audio/Sound.hpp"
#include "DebugLog.hpp"

#include <algorithm>
#include <cstdlib>
#include <malloc.h>
#include <cstring>
#include <string>

#include <nds.h>


#include "Global.hpp"
#include "platform/Slot2.hpp"
#include "net/GuestFiles.hpp"
#include "net/GuestLoad.hpp"
#include "net/NetGame.hpp"
#ifdef HLDS_CHILD
#include "net/AirDevice.hpp"
#endif
#include "Settings.hpp"
#include "HlRoomPresets.hpp"
#include "HlStereoMusic.hpp"
#include "HlFullGuest.hpp"
#include "audio/Arm7Audio.hpp"
#include "audio/DspAudio.hpp"
#include "game/Player.hpp"
#include "platform/CardWait.hpp"
#include "data/CardLoader.hpp"
#include "data/CardRead.hpp"
#include "data/LevelFile.hpp"
#include "game/Game.hpp"
#include "render/Camera.hpp"

namespace hlrt::SaveGame
{
    bool cardInUse(); // (game/SaveGame.hpp)
    bool busy();
}

namespace hlrt
{
    Sound sound;

    namespace
    {
        using namespace hldata;

        /// The music's ring: blocks of the track as they are in its file,
        /// which the ARM7 decodes and plays (HlStereoMusic.hpp) and
        /// musicTick keeps filled ahead of it (two thirds of a second: a
        /// frame of the game's held up by the card does not run it dry).
#if defined(HLDS_CHILD) && !HLDS_WITH(DECAY)
        // (A console sent the game has music only in a demo, whose tracks come
        // from the host as they are played, through rings of their own:
        // guest::demoMusicStart.)
        constexpr std::uint32_t kMusicRingBlocks = 1;
#else
        constexpr std::uint32_t kMusicRingBlocks = 8;
#endif
        alignas(32) std::uint16_t musicRing[kMusicRingBlocks * StereoMusic::kBlockWords];
#ifndef HLDS_CHILD
        /// A DSi's instead (MusicFill's size: 5.5 seconds, longer than a save
        /// takes a slow card to write; taken once, before any map, and kept).
        /// Null: the short one.
        std::uint8_t *longRing = nullptr;
        /// ... for `track`: where the ARM9 reads the card, a flashcard's, the
        /// menus' alone, whose lobby reads and writes files beside it. (Its
        /// pieces are four blocks each: in a map, too much for one frame.)
        bool inLongRing(int track) { return longRing != nullptr && (track == kTitleTrack || !global.cardOnArm9()); }
        static_assert(MusicFill::kPiece == kCardPiece);
        /// Read on at once while less than this is ahead; past it, a piece
        /// each kMusicFillGap blanks at most, for the ring to be filled a
        /// little at a time.
        constexpr std::uint32_t kMusicSoon = 12;
        constexpr std::uint32_t kMusicFillGap = 12;
#endif

        /// The music as loud as the player has it (the track itself is
        /// played at about four fifths of full): 0..256.
        int musicGain()
        {
            return settings.volume[kVolumeMusic] * 205 / 10;
        }
    } // namespace

    void Sound::init()
    {
        soundEnable();
        // A DSi's extras: its speakers' rate (32.7 or 47.6 kHz, as the
        // quality setting has it: sendMode, after the sound is switched on --
        // which puts it back to 32.7), and the DSP, used only for the room
        // effects' Enhanced. Neither exists on a DS.
        const bool dsi = Arm7Audio::dsiSpeakers();
#ifndef HLDS_CHILD
        if (longRing == nullptr && isDSiMode() && global.hasFat)
        {
            longRing = static_cast<std::uint8_t *>(memalign(32, MusicFill::kRingBytes));
            // (None where the ARM9 reads the card: read here, then.)
            if (longRing != nullptr)
                cardLoader.start();
        }
#endif
        // (Four may speak at once on a DSi; three on a DS.)
        mixer_.fourSpeak = isDSiMode();
        // (All of the speakers to the ordinary channels, until the DSP has
        // something for them: DspAudio. The rate: sendMode.)
        arm7Audio.setDsiRatio(8);
        // The game's own sound on the ARM7 (arm7/source/Audio.cpp), which
        // plays the clips where they are in memory: nothing is "loaded".
        up_ = arm7Audio.start();
        applyVolumes();
        // The menu's own sounds, for as long as the game runs.
        for (int n = 0; n < kUiSoundCount; ++n)
        {
            if (global.hasData)
                readClip(kUiSoundFiles[n], ui_[n]);
        }
        if (dsi)
            extended_ = settings.roomEffects == kRoomEnhanced && dspAudio.start();
        // The pipeline (the mix captured and played again on the ARM7, the
        // music and the room added) -- unless the DSP has the capture.
        sendMode();
        lastVblank_ = Global::vblanks();
    }

    void Sound::applyVolumes()
    {
        const auto effects = settings.volume[kVolumeEffects];
        mixer_.volume[static_cast<int>(SoundLayer::Player)] = effects;
        mixer_.volume[static_cast<int>(SoundLayer::World)] = effects;
        mixer_.volume[static_cast<int>(SoundLayer::Ui)] = effects;
        mixer_.volume[static_cast<int>(SoundLayer::Voice)] = settings.volume[kVolumeVoices];
        mixer_.volume[static_cast<int>(SoundLayer::Ambience)] = settings.volume[kVolumeAmbience];
        // (The music's is the ARM7's to apply. What is playing in the other
        // layers is told when it is next placed.)
        musicShown_ = (musicGain() * mixer_.focus) >> 8;
        arm7Audio.musicVolume(musicShown_);
        loopsDue_ = 0;
    }

    void Sound::focusTick(int ms)
    {
        // Someone is speaking: a word of a line in the air, or the next of
        // it to come (one too far off to be heard is not).
        bool speaking = false;
        for (const Speech &speech : speech_)
            speaking = speaking || (speech.busy() && speech.voice >= 0);
        const int focus = focus_.tick(ms, speaking, settings.dialogueFocus);
        if (focus == mixer_.focus)
            return;
        mixer_.focus = focus;
        // The music, told when it has moved a little, or arrived; the
        // ambience, looked at more often while it moves (loopsTick).
        const int music = (musicGain() * focus) >> 8;
        const int moved = music - musicShown_;
        const int floor = hldata::kFocusFloor[settings.dialogueFocus < hldata::kFocusChoices ? settings.dialogueFocus : 0];
        if (moved >= 4 || moved <= -4 || focus == 256 || focus == floor)
        {
            musicShown_ = music;
            arm7Audio.musicVolume(music);
        }
        if (loopsDue_ > 50)
            loopsDue_ = 50;
    }

    bool Sound::readClip(const char *name, Clip &clip, std::size_t most, bool *tooBig)
    {
        const DebugLog::Perf::CardWho cardWho("sound");
        clip = Clip();
        if (tooBig != nullptr)
            *tooBig = false;
        // The map's own, out of its archive; the menu's, out of the card's.
        const std::string inArchive = std::string("snd/") + name + ".hsn";
        std::FILE *file = std::fopen(global.mapPath(inArchive).c_str(), "rb");
        if (file == nullptr)
            file = std::fopen(global.commonPath(inArchive).c_str(), "rb");
        if (file == nullptr)
            return false;
        std::fseek(file, 0, SEEK_END);
        const long size = std::ftell(file);
        std::fseek(file, 0, SEEK_SET);
        // The header is checked against the file's real size before anything
        // in it sizes an allocation or is handed to the hardware.
        SoundHeader header;
        bool ok = size > static_cast<long>(sizeof(header)) && size < 4 * 1024 * 1024 &&
                  std::fread(&header, sizeof(header), 1, file) == 1 &&
                  soundHeaderValid(header, static_cast<std::uint32_t>(size));
        std::uint8_t *data = nullptr;
        if (ok && header.dataBytes > most)
        {
            ok = false;
            if (tooBig != nullptr)
                *tooBig = true;
        }
        if (ok)
        {
            data = static_cast<std::uint8_t *>(std::malloc(header.dataBytes));
            ok = data != nullptr && std::fread(data, 1, header.dataBytes, file) == header.dataBytes;
        }
        std::fclose(file);
        if (!ok)
        {
            std::free(data);
            return false;
        }
        // The ARM7 plays it out of memory itself: it must be there, not in
        // this processor's cache.
        DC_FlushRange(data, header.dataBytes);
        clip.data = data;
        clip.bytes = header.dataBytes;
        clip.loopWord = header.loopWord;
        clip.rate = header.rate;
        clip.ms = static_cast<std::uint32_t>((static_cast<std::uint64_t>(header.samples) * 1000) / header.rate);
        return true;
    }

#ifdef HLDS_CHILD
    bool Sound::borrowClip(const char *name, Clip &clip)
    {
        clip = Clip();
        const std::uint8_t *block = nullptr;
        std::uint32_t size = 0;
        SoundHeader header;
        if (!guest::borrow((std::string("snd/") + name + ".hsn").c_str(), block, size) || size <= sizeof(header))
            return false;
        std::memcpy(&header, block, sizeof(header));
        if (!soundHeaderValid(header, size))
            return false;
        auto *data = const_cast<std::uint8_t *>(block + sizeof(header));
        DC_FlushRange(data, header.dataBytes);
        clip.data = data;
        clip.shared = true;
        clip.bytes = header.dataBytes;
        clip.loopWord = header.loopWord;
        clip.rate = header.rate;
        clip.ms = static_cast<std::uint32_t>((static_cast<std::uint64_t>(header.samples) * 1000) / header.rate);
        return true;
    }
#endif

    void Sound::prepare()
    {
        const LevelView &view = level.view;
        const int count = static_cast<int>(view.soundCount) < kMaxSounds ? static_cast<int>(view.soundCount) : kMaxSounds;
        stats_ = LoadStats();
        prepared_ = true;
        clips_ = static_cast<Clip *>(std::calloc(count + 1, sizeof(Clip)));
        // (Two lists: what the map plays, then which of it is its own things'.)
        kept_ = static_cast<bool *>(std::calloc(2 * (view.soundCount + 1), sizeof(bool)));
        if (clips_ == nullptr || kept_ == nullptr)
        {
            std::free(clips_);
            std::free(kept_);
            clips_ = nullptr;
            kept_ = nullptr;
            stats_.tableFailed = true;
            return;
        }
        count_ = count;
        played_ = static_cast<std::uint32_t *>(std::calloc(view.logicCount / 32 + 1, sizeof(std::uint32_t)));
        // The ambient sounds whose pitch and volume move as they play.
        rampCount_ = 0;
        rampMs_ = 0;
        if (fullGuest())
            rampsMake();
        lazy_ = static_cast<std::uint8_t *>(std::calloc(count + 1, 1));
    }

    void Sound::load(std::size_t keepBack)
    {
        const LevelView &view = level.view;
#ifndef HLDS_CHILD
        // (Nothing of the map's let go for room while it is read: until the
        // end, whichever way it comes.)
        loading_ = true;
        struct Loading
        {
            bool &on;
            ~Loading() { on = false; }
        } loading{loading_};
#endif
        if (!prepared_)
            prepare();
        prepared_ = false;
        bool *const kept = kept_;
        kept_ = nullptr;
        if (clips_ == nullptr)
            return;
        const int count = count_;
        soundsKept(view.logic, view.logicCount, view.logicSounds, view.logicSoundCount,
                   view.soundCount, kept, view.modelSounds, view.modelSoundCount, nullptr,
                   commonsOf(view.header->version));
        // (Not a weapon's the map has not: read when it is first played.)
        for (std::uint32_t i = 0; i < view.soundCount; ++i)
            kept[i] = kept[i] && !view.soundLazyAt(i);
        for (int i = 0; lazy_ != nullptr && i < count; ++i)
            lazy_[i] = view.soundLazyAt(i) && view.soundThere(i) ? 1 : 0;
        for (int k = 0; k < kLazyClips; ++k)
            lazyClip_[k] = -1;
#ifdef HLDS_CHILD
        // Sent the game: every sound the map was sent, in the order it was
        // sent -- those kept, then the rest -- each borrowed from the group's
        // base or read as it comes, straight into its clip.
        for (int pass = 0; pass < 2; ++pass)
        {
            for (int i = 0; i < count; ++i)
            {
                if (kept[i] != (pass == 0) || !view.soundThere(i))
                    continue;
                // (The later weapons' sounds, read when first played on a card,
                // cannot be here: the map's stream is over by then. Those the
                // base has are borrowed now -- they cost nothing -- and the
                // rest go without.)
                if (lazy_ != nullptr && lazy_[i] && !global.twlChild)
                {
                    if (borrowClip(view.sound(i).name, clips_[i]))
                    {
                        lazy_[i] = 0;
                        ++loaded_;
                    }
                    continue;
                }
                // (At full quality, in DSi mode: the better copy, if it is next.)
                char twin[sizeof(SoundRef)];
                if ((global.twlChild && soundTwinName(view.sound(i), twin, sizeof(twin)) && readClip(twin, clips_[i])) ||
                    borrowClip(view.sound(i).name, clips_[i]) || readClip(view.sound(i).name, clips_[i]))
                {
                    if (lazy_ != nullptr)
                        lazy_[i] = 0;
                    ++loaded_;
                    bytes_ += static_cast<int>(clips_[i].bytes);
                    if (!clips_[i].shared)
                        guest::count(hldata::GuestKind::Sound, clips_[i].bytes);
                }
                // (In DSi mode the map's files may have it, though it did not come with it.)
                else if (lazy_ != nullptr && global.twlChild)
                    lazy_[i] = 1;
            }
        }
        std::free(kept);
        lastVblank_ = Global::vblanks();
        resumeMusic();
        return;
#endif
        // In three goes, as long as there is room above what play keeps back:
        // the map's own things' sounds (its ambients, its doors and lifts),
        // then the rest of what it plays (the player's, its models'), then
        // the later weapons'. Left with too little (a DS, a big map), it does
        // without the last rather than without its memory, and what was not
        // read is read when first played, if there is room then.
        // (The common sounds' names, read through a window as they come.)
        stemsOpen();
        const int laterFrom = static_cast<int>(kCommonSoundsBefore30);
        const int laterTo = static_cast<int>(commonsOf(view.header->version));
        bool *const own = kept + view.soundCount + 1;
        soundsKept(view.logic, view.logicCount, view.logicSounds, view.logicSoundCount, view.soundCount, own,
                   nullptr, 0, nullptr, static_cast<std::uint32_t>(laterTo));
        for (std::uint32_t i = 0; i < view.soundCount; ++i)
            own[i] = own[i] && !view.soundLazyAt(i);
        for (std::uint32_t i = 0; i < view.soundCount && i < static_cast<std::uint32_t>(laterTo); ++i)
            own[i] = false;
        for (int pass = 0; pass < 3; ++pass)
        for (int i = 0; i < count; ++i)
        {
            const bool later = i >= laterFrom && i < laterTo;
            const int of = later ? 2 : (own[i] ? 0 : 1);
            if (of != pass || !kept[i] || !view.soundThere(i))
                continue;
            ++stats_.kept;
            const std::size_t headroom = global.heapHeadroom();
            // (Room for the clip's own block as well: a few bytes.)
            const std::size_t room = headroom > keepBack + 64 ? headroom - keepBack - 64 : 0;
            // (A DSi has the memory for the better copy, where there is one.)
            char twin[sizeof(SoundRef)];
            bool tooBig = false;
            const SoundRef ref = refOf(i);
            if ((global.isDSi && soundTwinName(ref, twin, sizeof(twin)) &&
                 readClip(twin, clips_[i], room)) ||
                readClip(ref.name, clips_[i], room, &tooBig))
            {
                ++loaded_;
                ++stats_.loaded;
                bytes_ += static_cast<int>(clips_[i].bytes);
                continue;
            }
            if (tooBig)
                ++stats_.skippedRoom;
            else
                ++stats_.failed;
            // (Read when first played, then: lazyTouch. The map's own
            // things' too, which loop -- a lift, an ambient: one read that way
            // is not let go while a loop of it plays, clipInUse. The child
            // does not know what plays: not those, there.)
#ifndef HLDS_CHILD
            if (lazy_ != nullptr)
#else
            if (lazy_ != nullptr && pass > 0)
#endif
                lazy_[i] = 1;
        }
        std::free(kept);
        keepInPak();
        stemsClose();
        lastVblank_ = Global::vblanks();
#ifndef HLDS_CHILD
        // (The long ring's once the whole load is done, and it is filled
        // whole: holdMusic(false), which every load ends with.)
        if (inLongRing(-1))
            return;
#endif
        resumeMusic();
    }

    void Sound::keepInPak()
    {
        const DebugLog::Perf::CardWho cardWho("pak");
        // Every sound of the map that is not in memory -- those read when
        // first played, the words of its lines, those there was no room for
        // -- with an Expansion Pak, read into it now, once; and the better
        // copy a DSi plays, where there is one, beside it.
        if (slot2::pakBytes() == 0 || lazy_ == nullptr)
            return;
        const LevelView &view = level.view;
        const int count = static_cast<int>(view.soundCount);
        // (The lists of where each is, in the Pak too: a tight map has not
        // the heap for them. Words: the Pak takes no bytes.)
        auto table = [&]() -> const std::uint8_t **
        {
            std::uint8_t *at = slot2::take((count + 1) * sizeof(*pak_));
            if (at == nullptr)
                return nullptr;
            alignas(4) std::uint8_t zero[1024] = {};
            for (std::size_t n = 0; n < (count + 1) * sizeof(*pak_); n += sizeof(zero))
                slot2::write(at + n, zero, std::min<std::size_t>(sizeof(zero), (count + 1) * sizeof(*pak_) - n));
            return reinterpret_cast<const std::uint8_t **>(at);
        };
        pak_ = table();
        if (pak_ == nullptr)
            return;
        pakTwin_ = table();
        pakCount_ = count;
        for (int i = 0; i < count; ++i)
        {
            if (!view.soundThere(i) || (i < count_ && clips_[i].data != nullptr))
                continue;
            const SoundRef ref = refOf(i);
            const std::uint8_t *at = readIntoPak(ref.name);
            if (at == nullptr)
                continue; // (a Pak that is full keeps what it took: the map lets it go)
            // (Those read when first played, and the words of lines, are read
            // from here -- and the map's own things' that had no room, as
            // long as they do not loop: a clip read late can be let go while
            // a loop of it still plays.)
            slot2::write(reinterpret_cast<std::uint8_t *>(&pak_[i]), &at, sizeof(at));
            ++stats_.inPak;
            SoundHeader header;
            std::memcpy(&header, at, sizeof(header));
            if (i < count_ && clips_[i].data == nullptr && header.loopWord == hldata::kSoundNoLoop)
                lazy_[i] = 1;
            char twin[sizeof(SoundRef)];
            if (pakTwin_ != nullptr && soundTwinName(ref, twin, sizeof(twin)))
            {
                if (const std::uint8_t *better = readIntoPak(twin))
                {
                    slot2::write(reinterpret_cast<std::uint8_t *>(&pakTwin_[i]), &better, sizeof(better));
                    ++stats_.twinsInPak;
                }
            }
        }
    }

    const std::uint8_t *Sound::readIntoPak(const char *name)
    {
        const std::string inArchive = std::string("snd/") + name + ".hsn";
        std::FILE *file = std::fopen(global.mapPath(inArchive).c_str(), "rb");
        if (file == nullptr)
            file = std::fopen(global.commonPath(inArchive).c_str(), "rb");
        if (file == nullptr)
            return nullptr;
        std::fseek(file, 0, SEEK_END);
        const long size = std::ftell(file);
        std::fseek(file, 0, SEEK_SET);
        SoundHeader header;
        std::uint8_t *at = nullptr;
        if (size > static_cast<long>(sizeof(header)) && size < 4 * 1024 * 1024 &&
            std::fread(&header, sizeof(header), 1, file) == 1 &&
            soundHeaderValid(header, static_cast<std::uint32_t>(size)))
            at = slot2::take(sizeof(header) + header.dataBytes);
        bool ok = at != nullptr;
        if (ok)
        {
            alignas(4) std::uint8_t piece[1024];
            slot2::write(at, &header, sizeof(header));
            for (std::uint32_t done = 0; ok && done < header.dataBytes;)
            {
                const std::uint32_t n = std::min<std::uint32_t>(sizeof(piece), header.dataBytes - done);
                ok = std::fread(piece, 1, n, file) == n;
                if (ok)
                    slot2::write(at + sizeof(header) + done, piece, n);
                done += n;
            }
        }
        std::fclose(file);
        return ok ? at : nullptr;
    }

    const std::uint8_t *Sound::pakCopy(int index) const
    {
        if (pak_ == nullptr || index < 0 || index >= pakCount_ || pak_[index] == nullptr)
            return nullptr;
        if (pakTwin_ != nullptr && pakTwin_[index] != nullptr)
        {
            SoundHeader header;
            std::memcpy(&header, pakTwin_[index], sizeof(header));
            if (global.heapHeadroom() >= header.dataBytes + kPakLateKeep)
                return pakTwin_[index];
        }
        return pak_[index];
    }

    void Sound::stemsOpen()
    {
#ifndef HLDS_CHILD
        stemsClose();
        stemsFile_ = std::fopen(global.commonPath(kCommonStemsFile).c_str(), "rb");
        CommonStemsHeader header;
        if (stemsFile_ != nullptr &&
            (std::fread(&header, sizeof(header), 1, stemsFile_) != 1 || std::memcmp(header.magic, kCommonStemsMagic, 4) != 0 ||
             header.version != kCommonStemsVersion || header.count != static_cast<std::uint16_t>(CommonSound::Count) ||
             header.recordBytes != kCommonStemBytes))
            stemsClose(); // (a common archive of another converter: its sounds go unnamed)
#endif
    }

    void Sound::stemsClose()
    {
        if (stemsFile_ != nullptr)
            std::fclose(stemsFile_);
        stemsFile_ = nullptr;
        stemsFirst_ = -1;
        stemsHave_ = 0;
    }

    bool Sound::stemOf(int index, char *stem)
    {
        const DebugLog::Perf::CardWho cardWho("stems");
        // (Open, a window of records -- a map's sounds are asked for in
        // order; not, the one record, the file opened for it.)
        const bool once = stemsFile_ == nullptr;
        if (once)
        {
            stemsOpen();
            if (stemsFile_ == nullptr)
                return false;
        }
        if (index < stemsFirst_ || index >= stemsFirst_ + stemsHave_)
        {
            const int want = once ? 1 : kStemWindow;
            stemsHave_ = 0;
            if (std::fseek(stemsFile_, static_cast<long>(sizeof(CommonStemsHeader) + std::size_t(index) * kCommonStemBytes),
                           SEEK_SET) == 0)
                stemsHave_ = static_cast<int>(std::fread(stems_, kCommonStemBytes, static_cast<std::size_t>(want), stemsFile_));
            stemsFirst_ = index;
        }
        const bool ok = index >= stemsFirst_ && index < stemsFirst_ + stemsHave_;
        if (ok)
        {
            std::memcpy(stem, stems_[index - stemsFirst_], kCommonStemBytes);
            stem[kCommonStemBytes - 1] = '\0';
        }
        if (once)
            stemsClose();
        return ok;
    }

    SoundRef Sound::refOf(int index)
    {
        const LevelView &view = level.view;
#ifdef HLDS_CHILD
        return view.sound(static_cast<std::uint32_t>(index));
#else
        SoundRef ref{};
        if (index < 0 || static_cast<std::uint32_t>(index) >= view.soundCount)
            return ref;
        const std::uint32_t i = static_cast<std::uint32_t>(index);
        if (i >= view.commonSoundCount)
            return view.ownSounds[i - view.commonSoundCount];
        const CommonSoundRef &common = view.commonSounds[i];
        const int rate = common.rate & ~kCommonSoundLoops;
        char stem[kCommonStemBytes];
        if (rate == 0 || !stemOf(index, stem))
            return ref;
        soundCardNameOfStem(stem, rate, (common.rate & kCommonSoundLoops) != 0, ref.name);
        ref.twin = common.twin;
        return ref;
#endif
    }

    bool Sound::readLate(int index, Clip &clip)
    {
        const DebugLog::Perf::CardWho cardWho("speech");
        const std::uint8_t *copy = pakCopy(index);
        if (copy == nullptr)
            return readClip(refOf(index).name, clip);
        clip = Clip();
        SoundHeader header;
        std::memcpy(&header, copy, sizeof(header));
        auto *data = static_cast<std::uint8_t *>(std::malloc(header.dataBytes));
        if (data == nullptr)
            return false;
        std::memcpy(data, copy + sizeof(header), header.dataBytes);
        // (As readClip: the ARM7 plays it out of memory.)
        DC_FlushRange(data, header.dataBytes);
        clip.data = data;
        clip.bytes = header.dataBytes;
        clip.loopWord = header.loopWord;
        clip.rate = header.rate;
        clip.ms = static_cast<std::uint32_t>((static_cast<std::uint64_t>(header.samples) * 1000) / header.rate);
        return true;
    }

    bool Sound::lateRoom(int index, bool word) const
    {
        // Off the card, a clip is read whole while play goes on: it is only
        // tried with plenty of room (a word with less: kWordRoom). From the
        // Pak it is copied in a moment, so play's own reserve is all it must
        // leave.
        const std::uint8_t *copy = pakCopy(index);
        if (copy == nullptr)
            return global.heapHeadroom() >= (word ? kWordRoom : 200 * 1024);
        SoundHeader header;
        std::memcpy(&header, copy, sizeof(header));
        return global.heapHeadroom() >= header.dataBytes + kPakLateKeep;
    }

    void Sound::holdMusic()
    {
        // Put down where it is, to be taken up again: where it is is kept in
        // milliseconds.
        if (music_ != nullptr || musicLive_)
        {
            // (What has been handed over, less what the stream still has
            // in hand, less any silence after the end. One as it comes that
            // has not begun has not ended.)
            const std::uint32_t played = musicPlayed();
            const int track = musicTrack_;
            const bool over = musicLive_ ? played != 0 && arm7Audio.musicOver() : arm7Audio.musicOver();
            const std::uint32_t before = musicSkipped_;
            stopMusic();
            if (!over)
            {
                musicHeld_ = true;
                musicTrack_ = track;
                musicHeldMs_ = static_cast<std::uint32_t>(
                    (static_cast<std::uint64_t>(before + played) * 1000) / musicRate_);
            }
        }
    }

    void Sound::resumeMusic()
    {
        // (With the game standing still it stays put down: setPaused takes
        // it up again.)
        if (!musicHeld_ || paused_ || musicWaits_)
            return;
        musicHeld_ = false;
        const int track = musicTrack_;
        musicTrack_ = -1;
        // From the pair of the moment (the track's rate: what its stereo
        // file says).
        startMusic(track, static_cast<std::uint32_t>((static_cast<std::uint64_t>(musicHeldMs_) * kStereoRate) / 1000));
    }

    bool Sound::setDsp(bool on)
    {
        if (on == extended_)
            return extended_;
        // (The music is the ARM7's either way, and goes on.)
        if (on)
        {
            extended_ = dspAudio.start();
            if (extended_)
                dspAudio.room(room_); // (the room the player is in already)
        }
        else
        {
            dspAudio.stop();
            extended_ = false;
        }
        sendMode();
        return extended_;
    }

    void Sound::holdPipeline(bool hold)
    {
        const int was = held_;
        held_ = hold ? held_ + 1 : (held_ > 0 ? held_ - 1 : 0);
        if ((was == 0) != (held_ == 0))
        {
            sendMode();
            // (Let go of before the card is touched.)
            if (hold)
                arm7Audio.sync();
        }
    }

    void Sound::sendMode()
    {
        // (The DSP's rooms take what the pipeline sends them, at half of
        // 47605 Hz: the pipeline at that rate then.)
        const std::uint8_t effects = extended_                         ? kAudioEffectsEnhanced
                                     : settings.roomEffects == kRoomOff ? kAudioEffectsOff
                                                                       : kAudioEffectsClassic;
#ifdef HLDS_CHILD
        // (Sent the game, the speakers stay at their one rate: dsiSpeakers.)
        const std::uint8_t quality = kQualityStandard;
#else
        const std::uint8_t quality = extended_ ? kQualityHigh : lent_ ? kQualityStandard : settings.soundQuality;
#endif
        // A DSi's speakers fed at the pipeline's rate: 47.6 kHz at the high
        // quality (and for the DSP, which is made for it), else 32.7.
        const int hz = quality == kQualityHigh ? 47 : 32;
        if (Arm7Audio::dsiSpeakers() && hz != dsiHz_)
        {
            dsiHz_ = hz;
            arm7Audio.setDsiRate(hz);
        }
#ifdef HLDS_CHILD
        // (Sent the game: the plain way, every sound straight to the
        // speakers, as a program's own sound is -- not captured and played
        // again by the ARM7. Started by Download Play on a 3DS, what went
        // through the capture was never heard; and a console sent the game
        // has no music for it to mix. In DSi mode, as on a card.)
        arm7Audio.setMode(global.twlChild && held_ == 0, effects, settings.outputMode, quality);
#else
        arm7Audio.setMode(held_ == 0, effects, settings.outputMode, quality);
#endif
        // (The room the player is in, again: a pipeline started afresh has
        // none.)
        arm7Audio.setRoom(room_);
    }

    void Sound::applySoundMode()
    {
        const bool wantDsp = settings.roomEffects == kRoomEnhanced && DspAudio::available();
        // (Lent for a moment: the settings are applied when it is back.)
        if (lent_)
            return;
        if (wantDsp != extended_)
            setDsp(wantDsp);
        else
            sendMode();
        if (settings.roomEffects == kRoomEnhanced && !extended_)
            settings.roomEffects = kRoomClassic; // (the DSP would not)
    }

    void Sound::lend(bool lent)
    {
        if (lent == lent_ || !up_)
            return;
        lent_ = lent;
        if (!lent)
            applySoundMode();
        else if (extended_)
            setDsp(false);
        else
            sendMode();
    }

    void Sound::unload()
    {
        if (up_)
            arm7Audio.stopAll();
        // (A new map is no room until it says otherwise.)
        if (room_ != 0)
        {
            room_ = 0;
            arm7Audio.setRoom(0);
            dspAudio.room(0);
        }
        fading_[0] = fading_[1] = Fading();
        for (int v = 0; v < Mixer::kVoices; ++v)
        {
            mixer_.stop(v);
            voices_[v] = Voice();
        }
        // The music is put down where it is, to be taken up again: a map
        // takes seconds to load, and nothing would feed it.
        holdMusic();
#ifndef HLDS_CHILD
        musicLate_ = false; // (taken up by the load's end)
        cardLoader.settle();
#endif
        // (The ARM7 has let go of everything before it is freed.)
        arm7Audio.settle();
        for (int i = 0; i < count_; ++i)
        {
            if (!clips_[i].shared)
                std::free(clips_[i].data);
        }
        for (Speech &speech : speech_)
        {
            releaseWord(speech, 0);
            releaseWord(speech, 1);
            speech = Speech();
        }
        std::free(played_);
        played_ = nullptr;
        std::free(ramps_);
        ramps_ = nullptr;
        rampCount_ = 0;
        std::free(lazy_);
        lazy_ = nullptr;
        for (int k = 0; k < kLazyClips; ++k)
            lazyClip_[k] = -1;
        // (It, and what it points at, are let go with the map: slot2::reset.)
        pak_ = nullptr;
        pakTwin_ = nullptr;
        pakCount_ = 0;
        std::free(clips_);
        clips_ = nullptr;
        std::free(kept_);
        kept_ = nullptr;
        prepared_ = false;
        count_ = 0;
        loaded_ = 0;
        bytes_ = 0;
    }

    void Sound::place(const fx *pos, int volume, int radius, int &outVolume, int &outPan) const
    {
        const fx d[3] = {pos[0] - camera.pos[0], pos[1] - camera.pos[1], pos[2] - camera.pos[2]};
        const fx distance = fxLength(d);
        outVolume = soundGain(volume, fxToInt(distance), radius);
        // To one side by how far round it is: straight ahead and straight
        // behind are the middle.
        outPan = 64;
        if (distance > fxFromInt(8))
        {
            const std::int64_t side = static_cast<std::int64_t>(d[0]) * camera.right[0] +
                                      static_cast<std::int64_t>(d[1]) * camera.right[1] +
                                      static_cast<std::int64_t>(d[2]) * camera.right[2];
            outPan = 64 + static_cast<int>((side * 56) / (static_cast<std::int64_t>(distance) << kFxShift));
            outPan = outPan < 0 ? 0 : (outPan > 127 ? 127 : outPan);
        }
    }

    /// Play `clip` in `layer`, `volume` loud (0..127, before the layer's own
    /// volume) and `pan` to one side (0..127). The voice it got, or -1 if it
    /// is not to be heard.
    int Sound::start(SoundLayer layer, const Clip &clip, int volume, int pan, bool loop, int tag, int pitch)
    {
        if (!up_ || (paused_ && layer != SoundLayer::Ui))
            return -1;
        const int gain = mixer_.scaled(layer, volume);
        if (gain < 3)
            return -1;
        const int v = mixer_.take(layer, gain);
        if (v < 0)
            return -1;
        if (mixer_.voices[v].active)
            retire(v);
        // (The unit of speed: 1024 is as recorded.)
        int rate = (1024 * pitch) / 100;
        rate = rate < 64 ? 64 : (rate > 4095 ? 4095 : rate);
        auto playIt = [&]()
        {
            return arm7Audio.play(clip.data, clip.bytes / 4, clip.loopWord, clip.rate, gain * 2, pan * 2, rate,
                                  layer == SoundLayer::Ui);
        };
        std::uint16_t handle = playIt();
        if (handle == 0 && (fading_[0].handle != 0 || fading_[1].handle != 0))
        {
            // No channel: what was on its way out is out now.
            killFading();
            handle = playIt();
        }
        if (handle == 0)
        {
            // The hardware has no channel for it, whatever the count says
            // (something of its own is on one): then what matters least of
            // all that is playing gives its channel up, and it is asked
            // again. A sound is never taken as played that was not.
            const int least = mixer_.weakest();
            if (least < 0 || (layer != SoundLayer::Ui && layer != SoundLayer::Voice &&
                              Mixer::rank(mixer_.voices[least].layer) > Mixer::rank(layer)))
                return -1;
            stop(least);
            handle = playIt();
            if (handle == 0)
                return -1;
        }
        voices_[v] = Voice();
        voices_[v].handle = handle;
#ifndef HLDS_CHILD
        voices_[v].data = clip.data;
        clip.playedAt = stamp();
#endif
        voices_[v].shown = static_cast<std::uint8_t>(gain);
        voices_[v].pan = static_cast<std::uint8_t>(pan);
        voices_[v].rate = static_cast<std::uint16_t>(rate);
        voices_[v].hz = clip.rate;
        // (Over when the ARM7 says it has ended -- frame(); the time, twice
        // what it should take, only in case that is never heard.)
        mixer_.start(v, layer, gain, loop ? -1 : static_cast<std::int32_t>(clip.ms * 100 / pitch) * 2 + 500, tag);
        return v;
    }

    void Sound::stop(int v)
    {
        if (voices_[v].handle != 0)
            arm7Audio.stop(voices_[v].handle);
        voices_[v] = Voice();
        mixer_.stop(v);
    }

    void Sound::retire(int v)
    {
        const std::uint16_t handle = voices_[v].handle;
        const int level = voices_[v].shown;
#ifndef HLDS_CHILD
        const std::uint8_t *data = voices_[v].data;
#endif
        voices_[v] = Voice();
        mixer_.stop(v);
        if (handle == 0)
            return;
        // (Too quiet to click, or the game standing still: simply stopped.)
        if (level < 8 || paused_)
        {
            arm7Audio.stop(handle);
            return;
        }
        // A place on the way out; if both are taken, the older has had its
        // time.
        int slot = fading_[0].handle == 0 ? 0 : (fading_[1].handle == 0 ? 1 : -1);
        if (slot < 0)
        {
            arm7Audio.stop(fading_[0].handle);
            fading_[0] = fading_[1];
            slot = 1;
        }
        fading_[slot].handle = handle;
        fading_[slot].level = static_cast<std::uint8_t>(level / 2);
#ifndef HLDS_CHILD
        fading_[slot].data = data;
#endif
        arm7Audio.setVolume(handle, static_cast<int>(level));
    }

    /// Every frame: what is on its way out is half as loud again, and gone
    /// when there is nothing left of it (three or four frames).
    void Sound::fadeTick()
    {
        for (Fading &fading : fading_)
        {
            if (fading.handle == 0)
                continue;
            fading.level = static_cast<std::uint8_t>(fading.level / 2);
            if (fading.level < 4)
            {
                arm7Audio.stop(fading.handle);
                fading = Fading();
            }
            else
            {
                arm7Audio.setVolume(fading.handle, static_cast<int>(fading.level * 2));
            }
        }
    }

    void Sound::killFading()
    {
        for (Fading &fading : fading_)
        {
            if (fading.handle != 0)
                arm7Audio.stop(fading.handle);
            fading = Fading();
        }
    }

    /// A weapon's sound the map has not, about to be played: read now if it
    /// is not in memory (a frame's wait, once), and said to be played.
    void Sound::lazyTouch(int sound)
    {
        if (lazy_ == nullptr || sound < 0 || sound >= count_ || lazy_[sound] == 0)
            return;
        // In DSi mode there is room: what has come stays, for the map.
        if (global.twlChild)
        {
            const SoundRef ref = refOf(sound);
            if (clips_[sound].data == nullptr)
                readClip(ref.name, clips_[sound]);
            return;
        }
        const std::uint32_t now = Global::vblanks();
        const int slots = lazySlots();
        for (int k = 0; k < slots; ++k)
        {
            if (lazyClip_[k] == sound)
            {
                lazyPlayed_[k] = now;
                return;
            }
        }
        // A place: an empty one, or the one played longest ago -- as long as
        // it is over, at the slowest it may be played (twice as long) and a
        // half second more.
        int place = -1;
        for (int k = 0; k < slots && place < 0; ++k)
            place = lazyClip_[k] < 0 ? k : -1;
        if (place < 0)
        {
            std::uint32_t oldest = 0;
            for (int k = 0; k < slots; ++k)
            {
                const std::uint32_t ago = now - lazyPlayed_[k];
                const std::uint32_t lasts = clips_[lazyClip_[k]].ms * 2 * 60 / 1000 + 30;
                if (ago > lasts && ago >= oldest && !clipInUse(clips_[lazyClip_[k]].data))
                {
                    oldest = ago;
                    place = k;
                }
            }
        }
        if (place < 0)
            return;
        if (lazyClip_[place] >= 0)
        {
            const int gone = lazyClip_[place];
            if (!clips_[gone].shared)
                std::free(clips_[gone].data);
            clips_[gone] = Clip();
            lazyClip_[place] = -1;
        }
        if (!lateRoom(sound))
        {
            ++stats_.lateSkippedRoom;
            return;
        }
        if (!readLate(sound, clips_[sound]))
        {
            ++stats_.lateFailed;
            return;
        }
        lazyClip_[place] = sound;
        lazyPlayed_[place] = now;
    }

    bool Sound::lazyLetGo()
    {
        if (lazy_ == nullptr || global.twlChild)
            return false;
        // (The one played longest ago that is over: at the slowest it may be
        // played, twice as long, and a half second more -- as lazyTouch
        // weighs them.)
        const std::uint32_t now = Global::vblanks();
        int place = -1;
        std::uint32_t oldest = 0;
        for (int k = 0; k < lazySlots(); ++k)
        {
            if (lazyClip_[k] < 0)
                continue;
            const std::uint32_t ago = now - lazyPlayed_[k];
            const std::uint32_t lasts = clips_[lazyClip_[k]].ms * 2 * 60 / 1000 + 30;
            if (ago > lasts && ago >= oldest && !clipInUse(clips_[lazyClip_[k]].data))
            {
                oldest = ago;
                place = k;
            }
        }
        if (place < 0)
            return false;
        const int gone = lazyClip_[place];
        if (!clips_[gone].shared)
            std::free(clips_[gone].data);
        clips_[gone] = Clip();
        lazyClip_[place] = -1;
        return true;
    }

#ifndef HLDS_CHILD
    std::uint16_t Sound::stamp()
    {
        return static_cast<std::uint16_t>(Global::vblanks() >> 4);
    }

    bool Sound::clipInUse(const std::uint8_t *data) const
    {
        if (data == nullptr)
            return false;
        for (const Voice &voice : voices_)
        {
            if (voice.data == data)
                return true;
        }
        for (const Fading &fading : fading_)
        {
            if (fading.handle != 0 && fading.data == data)
                return true;
        }
        for (const Speech &speech : speech_)
        {
            if (speech.chained != 0 && speech.chainData == data)
                return true;
        }
        return false;
    }

    bool Sound::letGoOne()
    {
        if (clips_ == nullptr || lazy_ == nullptr || loading_ || global.twlChild)
            return false;
        // Those read when first played, first: they are read so again.
        if (lazyLetGo())
        {
            ++stats_.letGo;
            return true;
        }
        // Then the map's own, nothing playing them: the one begun longest
        // ago (one never played, first of all). Not one begun this quarter
        // second or the last: a voice stopped a moment ago may not be off
        // the ARM7's channel yet.
        const std::uint16_t now = stamp();
        int pick = -1;
        std::uint16_t oldest = 0;
        for (int i = 0; i < count_; ++i)
        {
            const Clip &clip = clips_[i];
            if (clip.data == nullptr || clip.shared || clipInUse(clip.data))
                continue;
            const std::uint16_t age = static_cast<std::uint16_t>(now - clip.playedAt);
            if (clip.playedAt != 0 && age < 2)
                continue;
            const std::uint16_t weight = clip.playedAt == 0 ? 0xFFFF : age;
            if (pick < 0 || weight > oldest)
            {
                pick = i;
                oldest = weight;
            }
        }
        if (pick < 0)
            return false;
        // (Out of a place read when first played, too: it is gone.)
        for (int k = 0; k < kLazyClips; ++k)
            lazyClip_[k] = lazyClip_[k] == pick ? -1 : lazyClip_[k];
        bytes_ -= static_cast<int>(clips_[pick].bytes);
        --loaded_;
        std::free(clips_[pick].data);
        clips_[pick] = Clip();
        // Read when it is next played, as a later weapon's is: lazyTouch.
        lazy_[pick] = 1;
        ++stats_.letGo;
        return true;
    }
#endif

    int Sound::playOnce(const SoundEvent &event, int tag)
    {
        lazyTouch(event.sound);
        if (event.sound >= count_ || clips_[event.sound].data == nullptr)
            return -1;
        const Clip &clip = clips_[event.sound];
        int volume = event.volume, pan = 64;
        const bool placed = !(event.flags & kSoundHere);
        if (placed)
            place(event.pos, event.volume, event.radius, volume, pan);
        const int v = start(event.layer, clip, volume, pan, false, tag, event.pitch);
        if (v < 0 || !placed)
            return v;
        Voice &voice = voices_[v];
        voice.placed = true;
        voice.volume = event.volume;
        voice.radius = event.radius;
        for (int k = 0; k < 3; ++k)
            voice.pos[k] = event.pos[k];
        return v;
    }

    /// What something makes for as long as it moves (a lift, a train, a
    /// door that takes its time): round and round from where it is, until
    /// stopLoop. A sound that does not go round is played once -- in the
    /// place of the last its maker played, and only until stopLoop, as the
    /// game has it (doors/doormove1.wav is five seconds long, and a door
    /// may be open in half of one).
    void Sound::playLoop(const SoundEvent &event)
    {
        lazyTouch(event.sound);
        if (event.sound >= count_ || clips_[event.sound].data == nullptr)
            return;
        const Clip &clip = clips_[event.sound];
        if (!clip.loops())
        {
            stopLoop(event.tag);
            playOnce(event, event.tag);
            return;
        }
        // Already going round: it is where it is now (what moves as it makes
        // it -- an osprey), and it does not start twice.
        for (int v = 0; v < Mixer::kVoices; ++v)
        {
            const MixVoice &mix = mixer_.voices[v];
            if (mix.active && mix.layer == event.layer && mix.leftMs < 0 && mix.tag == event.tag)
            {
                for (int k = 0; k < 3; ++k)
                    voices_[v].pos[k] = event.pos[k];
                return;
            }
        }
        int volume = event.volume, pan = 64;
        const bool placed = !(event.flags & kSoundHere);
        if (placed)
            place(event.pos, event.volume, event.radius, volume, pan);
        const int v = start(event.layer, clip, volume, pan, true, event.tag, event.pitch);
        if (v < 0)
            return;
        Voice &voice = voices_[v];
        voice.placed = placed;
        voice.volume = event.volume;
        voice.radius = event.radius;
        for (int k = 0; k < 3; ++k)
            voice.pos[k] = event.pos[k];
    }

    void Sound::stopLoop(int tag)
    {
        const std::uint32_t moving = mixer_.movingOf(tag);
        for (int v = 0; v < Mixer::kVoices; ++v)
        {
            if ((moving >> v) & 1)
                retire(v);
        }
    }

    /// What has a place is put there again as the camera moves and turns:
    /// louder and quieter, and from one side to the other.
    void Sound::follow()
    {
        for (int v = 0; v < Mixer::kVoices; ++v)
        {
            Voice &voice = voices_[v];
            MixVoice &mix = mixer_.voices[v];
            if (!mix.active || !voice.placed || mix.layer == SoundLayer::Ambience)
                continue;
            int volume, pan;
            place(voice.pos, voice.volume, voice.radius, volume, pan);
            const int gain = mixer_.scaled(mix.layer, volume);
            const int dv = gain - voice.shown, dp = pan - voice.pan;
            if (dv > 2 || dv < -2)
            {
                voice.shown = static_cast<std::uint8_t>(gain);
                mix.gain = voice.shown;
                arm7Audio.setVolume(voice.handle, static_cast<int>(gain * 2));
            }
            if (dp > 3 || dp < -3)
            {
                voice.pan = static_cast<std::uint8_t>(pan);
                arm7Audio.setPanning(voice.handle, static_cast<int>(pan * 2));
            }
        }
    }

    void Sound::releaseWord(Speech &speech, int which)
    {
        std::free(speech.clip[which].data);
        speech.clip[which] = Clip();
    }

    __attribute__((noinline)) const SentenceWord &Sound::wordAt(const Speech &speech, int k) const
    {
        return speech.spoken ? speech.one : level.view.sentenceWords[speech.words[k]];
    }

    HL_FULL_CODE std::int32_t Sound::speechLeftMs(const Speech &speech) const
    {
        // (A word not in memory: about as long as the game's words are.)
        constexpr std::int32_t kWordMs = 400;
        std::int32_t left = speech.restMs > 0 ? speech.restMs : 0;
        if (speech.chained != 0)
            left += speech.chainMs;
        for (int k = speech.at; k < speech.count; ++k)
        {
            const std::uint16_t index = wordAt(speech, k).sound;
            left += index < count_ && clips_[index].data != nullptr ? static_cast<std::int32_t>(clips_[index].ms)
                                                                    : kWordMs;
        }
        return left;
    }

    HL_FULL_CODE void Sound::speakerLift(Speech &speech, int actor)
    {
        const ActorWorld &actors = hlrt::game.actors;
        for (int k = 0; k < 3; ++k)
            speech.lift[k] = actor < actors.count ? speech.pos[k] - actors.states[actor].pos[k] : 0;
    }

    HL_FULL_CODE void Sound::speakerFollow()
    {
        const ActorWorld &actors = hlrt::game.actors;
        for (Speech &speech : speech_)
        {
            if (!speech.placed || speech.actor < 0 || speech.actor >= actors.count ||
                (!speech.busy() && speech.voice < 0))
                continue;
            const ActorState &actor = actors.states[speech.actor];
            if (!actor.active)
                continue;
            for (int k = 0; k < 3; ++k)
                speech.pos[k] = actor.pos[k] + speech.lift[k];
            // (The word in the air with it: follow puts it there.)
            if (speech.voice >= 0)
            {
                Voice &voice = voices_[speech.voice];
                if (voice.placed && mixer_.voices[speech.voice].layer == SoundLayer::Voice)
                {
                    for (int k = 0; k < 3; ++k)
                        voice.pos[k] = speech.pos[k];
                }
            }
        }
    }

    int Sound::say(const SoundEvent &event)
    {
        const LevelView &view = level.view;
        // A sentence; or a word of a scene, said as a line of one.
        const bool spoken = (event.flags & kSoundSpoken) != 0;
        const int sentence = event.sound;
        if (spoken ? sentence >= static_cast<int>(view.soundCount)
                   : (sentence < 0 || sentence >= static_cast<int>(view.sentenceCount)))
            return -1;
        // Whose voice (hldata::speechSlotFor), as the game gives its
        // channels: this speaker's own -- a new line cuts in on their last,
        // and on nobody else's; else a silent one; else the line with the
        // least left to say. Never the player's own (the suit's) for
        // another's; and a line of nobody's (a panel's, a speaker's) never
        // cuts a person off: with every voice someone's, it is not said.
        const bool placed = !(event.flags & kSoundHere);
        const bool own = (event.flags & kSoundOwn) != 0;
        const std::int16_t actor =
            (event.tag & kSoundTagActor) ? static_cast<std::int16_t>(event.tag & 0x7FFF) : std::int16_t(-1);
        SpeakerSlot slots[kSpeakers];
        const int speakers = mixer_.fourSpeak ? kSpeakers : kSpeakers - 1;
        for (int i = 0; i < speakers; ++i)
        {
            slots[i].busy = speech_[i].busy();
            slots[i].placed = speech_[i].placed;
            slots[i].own = speech_[i].own;
            slots[i].actor = speech_[i].actor;
            slots[i].born = speech_[i].born;
            slots[i].leftMs = slots[i].busy && hldata::fullGuest() ? speechLeftMs(speech_[i]) : 0;
            for (int k = 0; k < 3; ++k)
                slots[i].pos[k] = speech_[i].pos[k];
        }
        const int slot = speechSlotFor(slots, speakers, placed, event.pos, actor, fxFromInt(96), own);
        if (slot < 0)
            return -1;
        Speech *speech = &speech_[slot];

        speech->count = 0;
        speech->at = 0;
        speech->spoken = spoken;
        if (spoken)
        {
            // (A word of a scene: as it was recorded, all of it.)
            speech->words[speech->count++] = 0;
            speech->one = SentenceWord{};
            speech->one.sound = static_cast<std::uint16_t>(sentence);
            speech->one.volume = 100;
            speech->volume = event.volume;
            speech->lineVolume = 127;
        }
        else
        {
            const SentenceRecord &record = view.sentences[sentence];
            for (int w = 0; w < record.wordCount && speech->count < kMaxSpoken; ++w)
                speech->words[speech->count++] = static_cast<std::uint16_t>(record.firstWord + w);
            // (As loud as the line is said and as whoever says it is far
            // off: a line from somewhere comes from there.)
            speech->volume = (record.volume * event.volume) / 127;
            speech->lineVolume = record.volume;
        }
        speech->pitch = event.pitch; // (each word has its own on top: SentenceWord)
        speech->placed = placed;
        speech->own = own;
        speech->radius = event.radius;
        for (int k = 0; k < 3; ++k)
            speech->pos[k] = event.pos[k];
        speech->restMs = 0;
        // (Said from their mouth, it stays at their mouth as they go.)
        if (placed && actor >= 0 && hldata::fullGuest())
            speakerLift(*speech, actor);
        speech->born = ++speechClock_;
        // (Whose line it is, if anybody's: their mouth moves as it is said.)
        speech->actor = actor;
        speech->mouth.stop();
        speech->leftMs = 1; // (the word in the air is cut short at the next tick)
        speech->cutMs = 0;
        // (Nor is the old line's next word, queued behind it, begun.)
        if (speech->chained != 0)
            arm7Audio.stop(speech->chained);
        speech->chained = 0;
        speech->chainBuffer = -1;
        // (What was read ahead was the old line's next word.)
        releaseWord(*speech, speech->cur ^ 1);
        speech->ahead = -1;
        speech->fetchLater = false;
        return slot;
    }

    /// The word after the one in the air, into the buffer that one is not
    /// in: read while there is time, so that the line does not stop for the
    /// card between two words.
    void Sound::readAhead(Speech &speech, int index)
    {
        const int other = speech.cur ^ 1;
        releaseWord(speech, other);
        speech.ahead = -1;
        if (index >= static_cast<int>(level.view.soundCount) || !level.view.soundThere(index) ||
            (index < count_ && clips_[index].data != nullptr))
            return;
        // (No room for it: the effects read lazily, and over, give way to
        // the voice, one at a time, before the word is left out.)
        bool room = lateRoom(index, true);
        while (!room && lazyLetGo())
            room = lateRoom(index, true);
        if (!room)
        {
            ++stats_.lateSkippedRoom;
            return;
        }
        if (!readLate(index, speech.clip[other]))
        {
            ++stats_.lateFailed;
            return;
        }
        if (up_)
            speech.ahead = index;
        else
            releaseWord(speech, other);
    }

    /// The word after the one in the air, read ahead: now, or, another
    /// thread being in the card -- a save in the middle of a write, which the
    /// frame would wait for, most of a second on a slow one; the loader --
    /// once it is out of it, while this word is said. (Not come by its end,
    /// it is read then.)
    void Sound::fetchNext(Speech &speech)
    {
        if (speech.at >= speech.count)
            return;
        const int index = wordAt(speech, speech.at).sound;
        bool taken = SaveGame::cardInUse();
#ifndef HLDS_CHILD
        taken = taken || cardLoader.reading();
#endif
        speech.fetchLater = taken && speech.ahead != index;
        if (!speech.fetchLater)
            readAhead(speech, index);
    }

    /// While a word is said, the next one queued behind it on its channel,
    /// to begin the moment it ends: no gap between the words of a line.
    /// (Only after a word that is said to its end, and only a word that is,
    /// whose sound is in memory already.)
    void Sound::chainNext(Speech &speech)
    {
        if (speech.chained != 0 || speech.cutMs > 0 || speech.at >= speech.count || speech.voice < 0)
            return;
        const std::uint16_t handle = voices_[speech.voice].handle;
        if (handle == 0 || !arm7Audio.playing(handle) || arm7Audio.queued(handle))
            return;
        const SentenceWord &word = wordAt(speech, speech.at);
        const std::uint16_t index = word.sound;
        if (index >= level.view.soundCount || !level.view.soundThere(index) ||
            (word.end != 0 && word.end < 100))
            return;
        const bool borrowed = index < count_ && clips_[index].data != nullptr;
        if (!borrowed && speech.ahead != index)
            return;
        const Clip &clip = borrowed ? clips_[index] : speech.clip[speech.cur ^ 1];
        const int pitch = (speech.pitch * (word.pitch != 0 ? word.pitch : 100)) / 100;
        const int loud = (speech.volume * word.volume) / 100;
        int volume = loud, pan = 64;
        if (speech.placed)
            place(speech.pos, loud, speech.radius, volume, pan);
        const int gain = mixer_.scaled(SoundLayer::Voice, volume);
        int rate = (1024 * pitch) / 100;
        rate = rate < 64 ? 64 : (rate > 4095 ? 4095 : rate);
        const std::uint16_t token =
            arm7Audio.chain(handle, clip.data, clip.bytes / 4, clip.loopWord, clip.rate, gain * 2, pan * 2, rate);
        if (token == 0)
            return;
        speech.chained = token;
#ifndef HLDS_CHILD
        clip.playedAt = stamp();
#endif
        speech.chainBuffer = borrowed ? -1 : speech.cur ^ 1;
        speech.chainMs = static_cast<std::int32_t>(clip.ms * 100 / (pitch > 0 ? pitch : 100));
        speech.chainLoud = loud;
        speech.chainRate = static_cast<std::uint16_t>(rate);
        speech.chainPitch = word.pitch != 0 ? word.pitch : 100;
        speech.chainVolume = word.volume;
        speech.chainData = clip.data;
        speech.chainBytes = clip.bytes;
        speech.chainHz = clip.rate;
        if (!borrowed)
            speech.ahead = -1; // (its buffer is the queued word's now)
        ++speech.at;
    }

    void Sound::speechTick(int ms)
    {
        // (A DS guest's matches have nobody else speaking.)
        if (hldata::fullGuest())
            speakerFollow();
        for (int s = 0; s < kSpeakers; ++s)
        {
            Speech &speech = speech_[s];
            if (!speech.busy() && speech.voice < 0)
            {
                speech.holdMs = speech.holdMs > ms ? speech.holdMs - ms : 0;
                continue;
            }
            speech.holdMs = kSpokenHoldMs;
            if (speech.leftMs > 0)
                speech.leftMs -= ms;
            if (speech.restMs > 0)
                speech.restMs -= ms;
            const bool ours = speech.voice >= 0 && mixer_.voices[speech.voice].active &&
                              mixer_.voices[speech.voice].layer == SoundLayer::Voice &&
                              mixer_.voices[speech.voice].tag == s;
            const std::uint16_t handle = ours ? voices_[speech.voice].handle : 0;

            // The next word has begun behind the last, on its own (the ARM7
            // started it the moment the last ended): it is the word in the
            // air now, and the one after it is fetched.
            if (ours && speech.chained != 0 && !arm7Audio.playing(handle) && arm7Audio.playing(speech.chained) &&
                !arm7Audio.queued(speech.chained))
            {
                releaseWord(speech, speech.cur);
                if (speech.chainBuffer >= 0)
                    speech.cur = speech.chainBuffer;
                Voice &voice = voices_[speech.voice];
                voice.handle = speech.chained;
#ifndef HLDS_CHILD
                voice.data = speech.chainData;
#endif
                voice.rate = speech.chainRate;
                voice.volume = static_cast<std::uint8_t>(speech.chainLoud);
                speech.wordPitch = speech.chainPitch;
                speech.wordVolume = speech.chainVolume;
                speech.leftMs = speech.chainMs * 2 + 500; // (only if its end is never heard)
                speech.restMs = speech.chainMs;
                mixer_.voices[speech.voice].leftMs = speech.leftMs;
                mouthBegin(speech, speech.chainData, speech.chainBytes, speech.chainHz, speech.chainRate);
                speech.cutMs = 0;
                speech.chained = 0;
                speech.chainBuffer = -1;
                fetchNext(speech);
                continue;
            }

            // Is the word in the air over? Heard to end (the ARM7 says so),
            // cut where the game cuts it, or -- too far off to be heard at
            // all -- its time taken.
            bool over;
            if (speech.voice < 0)
                over = speech.leftMs <= 0;
            else if (!ours)
                over = true;
            else
                over = handle == 0 || (!arm7Audio.playing(handle) && !arm7Audio.queued(speech.chained)) ||
                       speech.leftMs <= 0;
            if (speech.cutMs > 0)
            {
                speech.cutMs -= ms;
                over = over || speech.cutMs <= 0;
            }
            if (!over)
            {
                if (speech.fetchLater)
                    fetchNext(speech);
                chainNext(speech);
                continue;
            }

            // Over, and what was queued behind it never begun: it is said
            // the ordinary way below (its buffer is still the one ahead).
            if (speech.chained != 0)
            {
                arm7Audio.stop(speech.chained);
                --speech.at;
                if (speech.chainBuffer >= 0)
                    speech.ahead = wordAt(speech, speech.at).sound;
                speech.chained = 0;
                speech.chainBuffer = -1;
            }
            speech.fetchLater = false;
            // The word in the air is over: its voice and its memory can
            // go, and the next is said.
            if (ours)
            {
                // (A word read off the card is played out of memory that is
                // about to be given back: that one is stopped dead. One of
                // the map's own sounds may fade.)
                if (speech.clip[speech.cur].data != nullptr)
                    stop(speech.voice);
                else
                    retire(speech.voice);
            }
            speech.voice = -1;
            speech.cutMs = 0;
            // (The mouth is not shut between words: the next goes on from
            // it, as the game's does; the sentence's end shuts it.)
            releaseWord(speech, speech.cur);
            bool said = false;
            while (speech.at < speech.count && !said)
            {
                // How this word is said: the game's marks on it.
                const SentenceWord &word = wordAt(speech, speech.at++);
                const std::uint16_t index = word.sound;
                if (index >= level.view.soundCount || !level.view.soundThere(index))
                    continue;
                const int pitch = (speech.pitch * (word.pitch != 0 ? word.pitch : 100)) / 100;
                const int loud = (speech.volume * word.volume) / 100;
                speech.wordPitch = word.pitch != 0 ? word.pitch : 100;
                speech.wordVolume = word.volume;
                int volume = loud, pan = 64;
                if (speech.placed)
                    place(speech.pos, loud, speech.radius, volume, pan);
                // (In memory already, if something else of the map plays it.)
                const bool borrowed = index < count_ && clips_[index].data != nullptr;
                int v = -1;
                std::uint32_t lasts = 0;
                const Clip *spoken = nullptr; // (for the mouth)
                if (borrowed)
                {
                    lasts = clips_[index].ms;
                    v = start(SoundLayer::Voice, clips_[index], volume, pan, false, s, pitch);
                    spoken = &clips_[index];
                }
                else
                {
                    // Read ahead while the last word was said; or read now.
                    if (speech.ahead != index)
                        readAhead(speech, index);
                    if (speech.ahead != index)
                        continue; // (not on the card, or no memory for it)
                    speech.cur ^= 1;
                    speech.ahead = -1;
                    Clip &clip = speech.clip[speech.cur];
                    lasts = clip.ms;
                    v = start(SoundLayer::Voice, clip, volume, pan, false, s, pitch);
                    spoken = &clip;
                }
                if (v >= 0 && speech.placed)
                {
                    Voice &voice = voices_[v];
                    voice.placed = true;
                    voice.volume = static_cast<std::uint8_t>(loud);
                    voice.radius = speech.radius;
                    for (int k = 0; k < 3; ++k)
                        voice.pos[k] = speech.pos[k];
                }
                speech.voice = v;
                if (v >= 0 && spoken != nullptr)
                {
                    int rate = (1024 * pitch) / 100;
                    rate = rate < 64 ? 64 : (rate > 4095 ? 4095 : rate);
                    mouthBegin(speech, spoken->data, spoken->bytes, spoken->rate, rate);
                }
                // (Said faster it is over sooner; and a word may be cut off
                // before its end, which is how the game clips its speech.)
                const std::int32_t whole = static_cast<std::int32_t>(lasts * 100 / (pitch > 0 ? pitch : 100));
                const bool cut = word.end != 0 && word.end < 100;
                speech.restMs = cut ? whole * word.end / 100 : whole;
                if (v >= 0)
                {
                    // Heard: over when the ARM7 says it is (or where it is
                    // cut); the time is only in case its end is never heard.
                    speech.cutMs = cut ? whole * word.end / 100 : 0;
                    speech.leftMs = whole * 2 + 500;
                    mixer_.voices[v].leftMs = speech.leftMs;
                }
                else
                {
                    // (Too far off to be heard, it still takes its time.)
                    speech.cutMs = 0;
                    speech.leftMs = cut ? whole * word.end / 100 : whole + 20;
                }
                said = true;
            }
            if (!said)
            {
                speech.mouth.stop(); // (the sentence is over)
                speech.count = speech.at = 0;
                releaseWord(speech, speech.cur ^ 1);
                speech.ahead = -1;
                continue;
            }
            // ... and the word after it is fetched while this one is said.
            fetchNext(speech);
        }
        // The mouths of those speaking: their words read as far as they have
        // been played (HlMouth.hpp).
        for (Speech &speech : speech_)
        {
            if (speech.voice < 0 || speech.mouth.data == nullptr)
            {
                speech.mouth.open = 0;
                continue;
            }
            speech.played += speech.speed * static_cast<std::uint32_t>(ms);
            const std::uint32_t before = speech.mouth.at;
            speech.mouth.feed(speech.played / 1000);
            DebugLog::Perf::noteSpeechSamples(speech.mouth.at - before);
        }
    }

    void Sound::mouthBegin(Speech &speech, const std::uint8_t *data, std::uint32_t bytes, std::uint16_t hz, int rate)
    {
        // (A sentence's first word starts the mouth; the next ones go on
        // with it -- HlMouth.hpp.)
        if (speech.mouth.data != nullptr)
            speech.mouth.next(data, bytes, hz);
        else
            speech.mouth.start(data, bytes, hz);
        speech.played = 0;
        // (Thousandths of a sample a millisecond: hz samples a second, at
        // rate / 1024 of the speed it was made at.)
        speech.speed = (static_cast<std::uint32_t>(hz) * static_cast<std::uint32_t>(rate)) >> 10;
    }

    int Sound::mouthOf(int actor) const
    {
        if (actor < 0)
            return 0;
        for (const Speech &speech : speech_)
        {
            if (speech.actor == actor && speech.voice >= 0)
                return speech.mouth.open;
        }
        return 0;
    }

    bool Sound::speaking(int actor) const
    {
        if (actor < 0)
            return false;
        for (const Speech &speech : speech_)
        {
            if (speech.actor == actor && (speech.busy() || speech.voice >= 0 || speech.holdMs > 0))
                return true;
        }
        return false;
    }

    namespace
    {
        /// A track train's engine's pitch, in percent (plats.cpp's
        /// UpdateSound: 60 standing, 200 at a thousand units a second).
        int trainPitch(fx speed)
        {
            const int units = fxToInt(speed < 0 ? -speed : speed);
            const int pitch = 60 + units * (200 - 60) / 1000;
            return pitch > 200 ? 200 : pitch;
        }
    } // namespace

    HL_FULL_CODE void Sound::rampsMake()
    {
        const LevelView &view = level.view;
        AmbientRamp ramp;
        const std::uint32_t sounds = view.logicSoundCount < view.logicCount ? view.logicSoundCount : view.logicCount;
        int ramped = 0;
        for (std::uint32_t i = 0; i < sounds; ++i)
            ramped += ambientRampOf(view.logic[i], view.logicSounds[i], ramp) ? 1 : 0;
        ramps_ = ramped != 0 ? static_cast<Ramped *>(std::calloc(ramped, sizeof(Ramped))) : nullptr;
        for (std::uint32_t i = 0; i < sounds && ramps_ != nullptr; ++i)
        {
            if (!ambientRampOf(view.logic[i], view.logicSounds[i], ramp))
                continue;
            Ramped &r = ramps_[rampCount_++];
            r = Ramped();
            r.logic = static_cast<std::uint16_t>(i);
            r.ramp = ramp;
        }
    }

    /// Logic record `logic`'s ambient sound, if its pitch and volume move:
    /// whether it is heard, and as loud and as fast as it is now. `ramped`:
    /// the first of ramps_ not yet passed (the records are asked in order).
    HL_FULL_CODE bool Sound::rampNow(int logic, int &ramped, bool &on, int &volume, int &pitch) const
    {
        while (ramped < rampCount_ && ramps_[ramped].logic < logic)
            ++ramped;
        if (ramped >= rampCount_ || ramps_[ramped].logic != logic)
            return false;
        const Ramped &r = ramps_[ramped];
        on = r.sounding;
        volume = r.state.outVol * 127 / 100;
        pitch = r.state.outPitch;
        return true;
    }

    HL_FULL_CODE Sound::Ramped *Sound::rampOf(int logic)
    {
        for (int k = 0; k < rampCount_; ++k)
        {
            if (ramps_[k].logic == logic)
                return &ramps_[k];
        }
        return nullptr;
    }

    /// The ambient sounds whose pitch and volume move: switched on and off
    /// as their logic says, and moved on by the game's time since the last
    /// look, as the game moves them (HlSoundRamp.hpp).
    HL_FULL_CODE void Sound::rampsTick()
    {
        const LevelView &view = level.view;
        const int ms = rampMs_;
        rampMs_ = 0;
        for (int k = 0; k < rampCount_; ++k)
        {
            Ramped &r = ramps_[k];
            const LogicRecord &record = view.logic[r.logic];
            const LogicState &state = game.logic.states[r.logic];
            if (!(record.flags & kLogicToggle))
            {
                // One played once: moved on while it is heard; and heard
                // again (from the start) when its pitch or volume changes
                // after it has ended, as in the game -- if it can be heard.
                if (!r.sounding)
                    continue;
                const RampStep step = state.dead ? RampStep::Stop : ambientRampTick(r.ramp, r.state, ms);
                if (step == RampStep::Stop)
                {
                    rampHush(r);
                    r.sounding = false;
                }
                else if (step == RampStep::Changed)
                {
                    rampTell(r);
                }
                continue;
            }
            const bool running = state.running && !state.dead;
            if (running != r.running)
            {
                r.running = running;
                // (Each use spins one that spins further each time up a
                // step more, rather than switch it off.)
                if (running && !(r.sounding && lfoSpinSteps(r.ramp.lfo) != 0))
                {
                    ambientRampOn(r.ramp, r.state);
                    r.sounding = true;
                    if (played_ != nullptr)
                        played_[r.logic >> 5] &= ~(1u << (r.logic & 31));
                }
                else if (r.sounding && ambientRampOff(r.ramp, r.state))
                {
                    r.sounding = false;
                }
            }
            // (Taken away: gone at once.)
            if (state.dead)
                r.sounding = false;
            if (!r.sounding)
                continue;
            const RampStep step = ambientRampTick(r.ramp, r.state, ms);
            if (step == RampStep::Stop)
                r.sounding = false;
            // A sound that does not go round, and has ended, is heard again
            // when its pitch or volume is changed, as in the game.
            else if (step == RampStep::Changed && played_ != nullptr)
                played_[r.logic >> 5] &= ~(1u << (r.logic & 31));
        }
    }

    namespace
    {
        /// A pitch in percent as the ARM7's speed (1024 as recorded), within
        /// what a channel plays.
        int rateOf(int pitch)
        {
            const int rate = (1024 * pitch) / 100;
            return rate < 64 ? 64 : (rate > 4095 ? 4095 : rate);
        }
    } // namespace

    /// An ambient sound played once, whose pitch and volume move as it
    /// plays: from the start, as the game starts it (what it played before
    /// is stopped first). False: not one of those.
    HL_FULL_CODE bool Sound::rampHeard(const SoundEvent &event)
    {
        Ramped *r = rampOf(event.tag);
        if (r == nullptr || (level.view.logic[r->logic].flags & kLogicToggle))
            return false;
        rampHush(*r);
        ambientRampOn(r->ramp, r->state);
        r->sounding = true;
        r->heard = event;
        rampPlay(*r);
        return true;
    }

    /// It played as it is now.
    HL_FULL_CODE void Sound::rampPlay(Ramped &r)
    {
        SoundEvent event = r.heard;
        event.flags &= static_cast<std::uint8_t>(~kSoundLogic);
        event.volume = static_cast<std::uint8_t>(r.state.outVol * 127 / 100);
        event.pitch = r.state.outPitch;
        r.voice = -1;
        r.speech = -1;
        if (event.flags & kSoundSentence)
        {
            const int slot = say(event);
            if (slot >= 0)
            {
                r.speech = static_cast<std::int8_t>(slot);
                r.mark = speech_[slot].born;
            }
        }
        else
        {
            const int v = playOnce(event);
            if (v >= 0)
            {
                r.voice = static_cast<std::int8_t>(v);
                r.mark = voices_[v].handle;
            }
        }
    }

    /// Its new pitch and volume, to what plays it; or, if it has ended and
    /// can be heard from here, played again.
    HL_FULL_CODE void Sound::rampTell(Ramped &r)
    {
        const int loud = r.state.outVol * 127 / 100;
        if (r.speech >= 0 && speech_[r.speech].born == r.mark &&
            (speech_[r.speech].busy() || speech_[r.speech].voice >= 0))
        {
            // A line: each word at its own pitch on top, as it is said, and
            // the one queued behind it.
            Speech &speech = speech_[r.speech];
            speech.pitch = r.state.outPitch;
            speech.volume = (speech.lineVolume * loud) / 127;
            if (speech.voice >= 0 && voices_[speech.voice].handle != 0)
            {
                Voice &voice = voices_[speech.voice];
                voice.volume = static_cast<std::uint8_t>((speech.volume * speech.wordVolume) / 100);
                const int rate = rateOf((speech.pitch * speech.wordPitch) / 100);
                if (rate != voice.rate)
                {
                    voice.rate = static_cast<std::uint16_t>(rate);
                    arm7Audio.setRate(voice.handle, rate);
                }
            }
            if (speech.chained != 0)
            {
                speech.chainLoud = (speech.volume * speech.chainVolume) / 100;
                speech.chainRate = static_cast<std::uint16_t>(rateOf((speech.pitch * speech.chainPitch) / 100));
                arm7Audio.setRate(speech.chained, speech.chainRate);
            }
            return;
        }
        if (r.voice >= 0 && voices_[r.voice].handle == r.mark && r.mark != 0 && mixer_.voices[r.voice].active)
        {
            Voice &voice = voices_[r.voice];
            const int rate = rateOf(r.state.outPitch);
            if (rate != voice.rate)
            {
                voice.rate = static_cast<std::uint16_t>(rate);
                arm7Audio.setRate(voice.handle, rate);
            }
            // (Where it has a place, its new loudness is put there with the
            // rest: follow.)
            voice.volume = static_cast<std::uint8_t>(loud);
            if (!voice.placed)
            {
                const int gain = mixer_.scaled(mixer_.voices[r.voice].layer, loud);
                voice.shown = static_cast<std::uint8_t>(gain);
                mixer_.voices[r.voice].gain = voice.shown;
                arm7Audio.setVolume(voice.handle, gain * 2);
            }
            return;
        }
        // Ended. (Not played again where it would not be heard: a line goes
        // on taking a speaker's voice, and its words the card.)
        int volume = loud, pan = 64;
        if (!(r.heard.flags & kSoundHere))
            place(r.heard.pos, loud, r.heard.radius, volume, pan);
        if (mixer_.scaled((r.heard.flags & kSoundSentence) ? SoundLayer::Voice : r.heard.layer, volume) >= 3)
            rampPlay(r);
    }

    /// What it played stopped, if it is still that.
    HL_FULL_CODE void Sound::rampHush(Ramped &r)
    {
        if (r.voice >= 0 && voices_[r.voice].handle == r.mark && r.mark != 0 && mixer_.voices[r.voice].active)
            retire(r.voice);
        if (r.speech >= 0 && speech_[r.speech].born == r.mark)
        {
            // (Its next word, queued, is not begun; nor any after it.)
            Speech &speech = speech_[r.speech];
            if (speech.chained != 0)
                arm7Audio.stop(speech.chained);
            speech.chained = 0;
            speech.chainBuffer = -1;
            releaseWord(speech, speech.cur ^ 1);
            speech.ahead = -1;
            speech.count = speech.at;
            speech.cutMs = 1;
        }
        r.voice = -1;
        r.speech = -1;
    }

    void Sound::loopsTick()
    {
        const LevelView &view = level.view;
        if (rampCount_ != 0)
            rampsTick();
        int ramped = 0; // (the next of ramps_, as the records go by in order)
        // The loudest of the loops that are on, where the camera is: up to
        // kLoops of them while there are voices for it, and never fewer than
        // the layer's own share (the mixer sees to both).
        int want[kLoops], wantVolume[kLoops], wantPan[kLoops], wantWeight[kLoops], wantPitch[kLoops];
        int wanted = 0;
        const RecordList loops = recordsOf(game.logic, kWalkLoops);
        for (int k = 0; k < loops.count; ++k)
        {
            const std::uint32_t i = static_cast<std::uint32_t>(loops[k]);
            const LogicRecord &record = view.logic[i];
            const bool ambient = record.kind == static_cast<std::uint8_t>(LogicKind::Ambient) &&
                                 (record.flags & kLogicToggle);
            // (Something that turns hums for as long as it does; a track
            // train's engine runs for as long as it goes.)
            const bool train = record.kind == static_cast<std::uint8_t>(LogicKind::TrackTrain);
            const bool fan = record.kind == static_cast<std::uint8_t>(LogicKind::Rotating);
            const bool turning =
                (fan || train) && view.logicSoundCount > i && view.logicSounds[i].move != kNoSound;
            if (!ambient && !turning)
                continue;
            const std::uint32_t sample = ambient ? record.extra[0] : view.logicSounds[i].move;
            // (One whose pitch and volume move as it plays: as it is now.)
            bool on;
            int volume = -1, pitch;
            if (!(ambient && rampCount_ != 0 && rampNow(i, ramped, on, volume, pitch)))
            {
                // (A fan hums while it winds down, until it stands still.)
                on = (turning ? game.logic.states[i].speed != 0 : game.logic.states[i].running) &&
                     !game.logic.states[i].dead;
                pitch = ambient && record.pad != 0 ? record.pad : 100;
            }
            if (!on && played_ != nullptr)
                played_[i >> 5] &= ~(1u << (i & 31));
            if (!on || sample >= static_cast<std::uint32_t>(count_) || clips_[sample].data == nullptr)
                continue;
            // Something that does not go round is played once when it is
            // switched on, as the game plays it, and that is all.
            if (!clips_[sample].loops() && played_ != nullptr &&
                (played_[i >> 5] & (1u << (i & 31))))
                continue;
            // (A fan's or a train's engine as loud as its map says.)
            if (volume < 0)
                volume = ambient ? static_cast<int>(record.extra[2]) : moverVolume(record);
            int pan = 64;
            // How fast it plays: a train's engine higher the faster it goes;
            // a fan's hum higher and louder as it winds up, as the game's.
            if (train)
                pitch = trainPitch(game.logic.states[i].speed);
            else if (fan && fullGuest())
                fanPitchVolume(game.logic.states[i].speed, record.speed, volume, pitch, volume);
            // Something that does not go round is a sound heard once, the
            // world's (as one played each time it is used is): the place's
            // loops give way, a story's alarm or announcement does not.
            if (!clips_[sample].loops())
            {
                if (played_ == nullptr)
                    continue;
                SoundEvent once;
                once.sound = static_cast<std::uint16_t>(sample);
                once.volume = static_cast<std::uint8_t>(volume);
                once.pitch = static_cast<std::uint8_t>(pitch < 255 ? pitch : 255);
                if (turning && record.brush != kNoBrush)
                {
                    const MoverHull &hull = game.logic.movers[record.brush];
                    once.pos[0] = (hull.mins[0] + hull.maxs[0]) / 2;
                    once.pos[1] = (hull.mins[1] + hull.maxs[1]) / 2;
                    once.pos[2] = (hull.mins[2] + hull.maxs[2]) / 2;
                }
                else if (ambient && record.extra[1] != 0)
                {
                    for (int k = 0; k < 3; ++k)
                        once.pos[k] = record.move[k];
                    once.radius = static_cast<std::int16_t>(record.extra[1]);
                }
                else
                {
                    once.flags = kSoundHere;
                }
                if (playOnce(once, static_cast<int>(i)) >= 0)
                    played_[i >> 5] |= 1u << (i & 31);
                continue;
            }
            if (turning && record.brush != kNoBrush)
            {
                const MoverHull &hull = game.logic.movers[record.brush];
                const fx at[3] = {(hull.mins[0] + hull.maxs[0]) / 2, (hull.mins[1] + hull.maxs[1]) / 2,
                                  (hull.mins[2] + hull.maxs[2]) / 2};
                place(at, volume, kRadiusLarge, volume, pan);
            }
            else if (ambient && record.extra[1] != 0)
            {
                place(record.move, volume, static_cast<int>(record.extra[1]), volume, pan);
            }
            if (mixer_.scaled(SoundLayer::Ambience, volume) < 3)
                continue;
            // What is playing already is not put out by something only a
            // little louder: two of a loudness would change places ten
            // times a second.
            int weight = volume;
            for (int v = 0; v < Mixer::kVoices; ++v)
            {
                if (mixer_.voices[v].active && mixer_.voices[v].layer == SoundLayer::Ambience &&
                    mixer_.voices[v].tag == static_cast<int>(i))
                    weight += 12;
            }
            int at = wanted < kLoops ? wanted : kLoops - 1;
            if (wanted >= kLoops && weight <= wantWeight[at])
                continue;
            while (at > 0 && wantWeight[at - 1] < weight)
            {
                want[at] = want[at - 1];
                wantPitch[at] = wantPitch[at - 1];
                wantVolume[at] = wantVolume[at - 1];
                wantPan[at] = wantPan[at - 1];
                wantWeight[at] = wantWeight[at - 1];
                --at;
            }
            want[at] = static_cast<int>(i);
            wantPitch[at] = pitch;
            wantVolume[at] = volume;
            wantPan[at] = pan;
            wantWeight[at] = weight;
            if (wanted < kLoops)
                ++wanted;
        }
        // Those already playing stay on their voices (and are only told of
        // a change worth telling); the rest stop; the new ones start.
        bool placed[kLoops] = {};
        for (int v = 0; v < Mixer::kVoices; ++v)
        {
            MixVoice &mix = mixer_.voices[v];
            if (!mix.active || mix.layer != SoundLayer::Ambience)
                continue;
            int found = -1;
            for (int n = 0; n < wanted; ++n)
            {
                if (want[n] == mix.tag)
                    found = n;
            }
            if (found < 0)
            {
                // (What does not go round is left to finish.)
                if (mix.leftMs < 0)
                    retire(v);
                continue;
            }
            placed[found] = true;
            Voice &voice = voices_[v];
            const int gain = mixer_.scaled(SoundLayer::Ambience, wantVolume[found]);
            const int dv = gain - voice.shown, dp = wantPan[found] - voice.pan;
            if (dv > 2 || dv < -2)
            {
                voice.shown = static_cast<std::uint8_t>(gain);
                mix.gain = voice.shown;
                arm7Audio.setVolume(voice.handle, static_cast<int>(gain * 2));
            }
            if (dp > 3 || dp < -3)
            {
                voice.pan = static_cast<std::uint8_t>(wantPan[found]);
                arm7Audio.setPanning(voice.handle, static_cast<int>(voice.pan * 2));
            }
            // (A train's engine is higher the faster it goes: told of a
            // change worth telling. A fan's wind and an ambient sound's spin
            // and wobble: each of their steps.)
            const int rate = rateOf(wantPitch[found]);
            const int band =
                view.logic[want[found]].kind == static_cast<std::uint8_t>(LogicKind::TrackTrain) ? 16 : 0;
            if ((rate - voice.rate > band || voice.rate - rate > band) && !paused_)
            {
                voice.rate = static_cast<std::uint16_t>(rate);
                arm7Audio.setRate(voice.handle, voice.rate);
            }
        }
        for (int n = 0; n < wanted; ++n)
        {
            if (placed[n])
                continue;
            const LogicRecord &record = view.logic[want[n]];
            const bool ambient = record.kind == static_cast<std::uint8_t>(LogicKind::Ambient);
            const int sample = static_cast<int>(ambient ? record.extra[0] : view.logicSounds[want[n]].move);
            start(SoundLayer::Ambience, clips_[sample], wantVolume[n], wantPan[n], true, want[n], wantPitch[n]);
        }
        // What something made for as long as it moved (going round, or
        // played once and longer than the move), and is no longer there to
        // say it has stopped -- or has stopped, and its stop was never heard
        // (lost to a full queue, or to the pause).
        for (int v = 0; v < Mixer::kVoices; ++v)
        {
            const MixVoice &mix = mixer_.voices[v];
            if (!mix.active || mix.layer != SoundLayer::World || mix.tag < 0 ||
                mix.tag >= static_cast<int>(view.logicCount))
                continue;
            const LogicRecord &record = view.logic[mix.tag];
            const LogicState &state = game.logic.states[mix.tag];
            if (state.dead || (moverLoops(static_cast<LogicKind>(record.kind)) && !moverSounding(record, state)))
                stop(v);
        }
    }

    void Sound::roomTick()
    {
        // What the room sounds like: under water, that; otherwise the
        // nearest of the map's marked places that the player is within.
        int type = 0;
        if (player.state.waterLevel == 3)
        {
            type = kRoomUnderwater; // (the game's waterroom_type)
        }
        else
        {
            fx nearest = 0;
            const LevelView &view = level.view;
            for (std::uint32_t i = 0; i < view.roomCount; ++i)
            {
                const RoomRecord &room = view.rooms[i];
                const fx d[3] = {room.origin[0] - camera.pos[0], room.origin[1] - camera.pos[1],
                                 room.origin[2] - camera.pos[2]};
                const fx distance = fxLength(d);
                if (distance > fxFromInt(room.radius) || (type != 0 && distance >= nearest))
                    continue;
                // (A place marked "normal" counts: walking into one is how a
                // map ends an echo.)
                type = room.type == 0 ? -1 : room.type;
                nearest = distance;
            }
        }
        if (type == 0)
            return; // (in none: the last stays, as the game has it)
        type = type < 0 ? 0 : type;
        // (The ARM7's always: with the DSP's rooms too it keeps the water,
        // the left side's lateness and the sound itself made louder; the
        // DSP the reverb and the echo.)
        if (type != room_)
        {
            room_ = type;
            arm7Audio.setRoom(type);
        }
        if (dspAudio.up())
            dspAudio.room(type);
    }

#ifdef HLDS_CHILD_VRAMSOUND
    void Sound::vramTest(int rounds)
    {
        const Clip &plain = ui_[0];
        if (plain.data == nullptr)
            return;
        // Into bank D while it is the ARM9's (LCD, at 0x06860000), in words:
        // video memory takes no byte written to it.
        vramSetBankD(VRAM_D_LCD);
        auto *to = reinterpret_cast<volatile std::uint32_t *>(0x06860000);
        const auto *from = reinterpret_cast<const std::uint32_t *>(plain.data);
        for (std::uint32_t i = 0; i < (plain.bytes + 3) / 4; ++i)
            to[i] = from[i];
        // ... then the ARM7's, at its 0x06020000: an address only it reads.
        vramSetBankD(VRAM_D_ARM7_0x06020000);
        Clip inVram = plain;
        inVram.data = reinterpret_cast<std::uint8_t *>(0x06020000);
        inVram.shared = true;
        for (int round = 0; round < rounds; ++round)
        {
            start(SoundLayer::Ui, round % 2 == 0 ? inVram : plain, 127, 64, false);
            for (int blank = 0; blank < 60; ++blank)
            {
                Global::waitVBlank();
                frame();
            }
        }
    }
#endif

    void Sound::ui(int which, int volume)
    {
        if (which < 0 || which >= kUiSoundCount || ui_[which].data == nullptr)
            return;
        start(SoundLayer::Ui, ui_[which], volume, 64, false);
    }

    void Sound::quit()
    {
        stopMusic();
#ifndef HLDS_CHILD
        cardLoader.settle();
#endif
        dspAudio.stop();
        arm7Audio.shutdown();
    }

    void Sound::loadMatchWarning()
    {
#ifndef HLDS_CHILD
        for (int n = 0; n < kMatchWarningWords; ++n)
        {
            if (global.hasData && warning_[n].data == nullptr)
                readClip(kMatchWarningFiles[n], warning_[n]);
        }
#endif
    }

    void Sound::dropMatchWarning()
    {
        warningAt_ = -1;
        for (Clip &clip : warning_)
        {
            std::free(clip.data);
            clip = Clip();
        }
    }

    void Sound::matchWarning()
    {
        warningAt_ = 0;
        warningMs_ = 0;
    }

    void Sound::warningTick(int ms)
    {
        if (warningAt_ < 0 || (warningMs_ -= ms) > 0)
            return;
        if (warningAt_ >= kMatchWarningWords)
        {
            warningAt_ = -1;
            return;
        }
        const Clip &clip = warning_[warningAt_++];
        // (A word that is not there: on to the next, which will not be either.)
        if (clip.data == nullptr)
            return;
        start(SoundLayer::Ui, clip, 127, 64, false);
        // (ADPCM: two samples to a byte.)
        warningMs_ = clip.rate != 0 ? static_cast<int>(clip.bytes * 2000u / clip.rate) : 0;
    }

    void Sound::setPaused(bool paused)
    {
        if (paused == paused_)
            return;
        killFading();
        lastVblank_ = Global::vblanks();
        // Everything of the game's own stops where it is, and goes on from
        // there: slowed to the slowest a channel goes, and silent, for as
        // long as the game stands still (Sound.hpp).
        for (int v = 0; v < Mixer::kVoices; ++v)
        {
            const Voice &voice = voices_[v];
            if (!mixer_.voices[v].active || mixer_.voices[v].layer == SoundLayer::Ui || voice.handle == 0)
                continue;
            if (paused)
            {
                // (A channel's clock is sixteen bits of the 16.7 MHz bus:
                // 256 Hz is as slow as it goes. A little above that.)
                const int slow = (300 * 1024) / (voice.hz > 0 ? voice.hz : 11025) + 1;
                arm7Audio.setVolume(voice.handle, 0);
                arm7Audio.setRate(voice.handle, static_cast<int>(slow));
            }
            else
            {
                arm7Audio.setRate(voice.handle, voice.rate);
                arm7Audio.setVolume(voice.handle, static_cast<int>(voice.shown * 2));
            }
        }
        if (paused)
        {
            // (The music is put down as it is across a load, and taken up
            // from the same moment.)
            holdMusic();
            paused_ = true;
        }
        else
        {
            paused_ = false;
            resumeMusic();
        }
    }

#ifndef HLDS_CHILD
    bool Sound::musicOverFiles() const { return inLongRing(kTitleTrack); }
#endif

    int Sound::musicTrack() const
    {
        return musicTrack_;
    }

    std::uint32_t Sound::musicMs() const
    {
        if (musicHeld_)
            return musicHeldMs_;
        if (music_ == nullptr && !musicLive_)
            return 0;
        const std::uint32_t played = musicPlayed();
        return static_cast<std::uint32_t>((static_cast<std::uint64_t>(musicSkipped_ + played) * 1000) / musicRate_);
    }

    void Sound::setMusic(int track, std::uint32_t ms)
    {
        stopMusic();
        musicHeld_ = false;
        musicTrack_ = -1;
        if (track < 0)
            return;
        // Put down at that moment, and taken up from it -- at once, or when
        // the game next goes on, as any music that was put down is.
        musicHeld_ = true;
        musicTrack_ = track;
        musicHeldMs_ = ms;
        resumeMusic();
    }

    void Sound::startMusic(int track, std::uint32_t skip)
    {
        const DebugLog::Perf::CardWho cardWho("music");
        if (track == musicTrack_ && (music_ != nullptr || musicLive_))
            return;
        stopMusic();
        if (!up_)
            return;
#ifndef HLDS_CHILD
        // (The ring still being read into, for a track just stopped: this one
        // is put down where it would begin, and taken up some frames on.)
        const bool wait = longRing != nullptr && !cardLoader.idle();
        if (wait || musicLate_)
        {
            musicLate_ = wait;
            musicHeld_ = wait;
            if (wait)
            {
                musicTrack_ = track;
                musicHeldMs_ = static_cast<std::uint32_t>((static_cast<std::uint64_t>(skip) * 1000) / kStereoRate);
                return;
            }
        }
#endif
#ifdef HLDS_CHILD
        // A demo's track, on a console in DSi mode: from the host, as it is
        // played, at the block that holds the moment.
        if (fullGuest())
        {
            const std::uint32_t block = skip / StereoMusic::kPairsPerBlock;
            if (guest::demoMusicStart(track, block))
            {
                musicLive_ = true;
                musicTrack_ = track;
                musicRate_ = kStereoRate;
                musicSkipped_ = block * StereoMusic::kPairsPerBlock;
                musicShown_ = (musicGain() * mixer_.focus) >> 8;
                return;
            }
        }
#endif
        // The ARM7 plays it, in stereo: the track's stereo file, its blocks
        // into the ring as they are.
#if defined(HLDS_CHILD) && HLDS_WITH(DECAY)
        StereoHeader header;
        std::uint32_t length = 0, all = 0;
        if (!global.guestCard || !files::musicOpen(track, length, all))
            return;
        header.blocks = DemoMusicFeed::blocksOf(length);
        header.pairs = all;
        header.rate = kStereoRate;
        const std::uint32_t block = skip / StereoMusic::kPairsPerBlock;
        if (block >= header.blocks)
        {
            files::musicClose();
            return;
        }
        MusicFile *const file = &musicFile_;
        file->at = length - (header.blocks - block) * DemoMusicFeed::kBlockBytes;
#else
        char name[16];
        musicFileName(track, name, sizeof(name));
        const std::string path = global.gamePath("music/") + name;
        std::FILE *file = std::fopen(path.c_str(), "rb");
        if (file == nullptr)
            return;
        StereoHeader header;
        std::fseek(file, 0, SEEK_END);
        const long size = std::ftell(file);
        std::fseek(file, 0, SEEK_SET);
        const long blockBytes = StereoMusic::kBlockWords * 2;
        if (std::fread(&header, sizeof(header), 1, file) != 1 || std::memcmp(header.magic, kStereoMagic, 4) != 0 ||
            header.version != kSoundVersion || header.blocks == 0 || header.rate == 0 ||
            size != static_cast<long>(sizeof(header)) + static_cast<long>(header.blocks) * blockBytes)
        {
            std::fclose(file);
            return;
        }
        // Taken up part of the way in, if it was put down there: at the
        // block that holds the moment.
        const std::uint32_t block = skip / StereoMusic::kPairsPerBlock;
        if (block >= header.blocks)
        {
            std::fclose(file); // (it was over already)
            return;
        }
        std::fseek(file, static_cast<long>(sizeof(header)) + static_cast<long>(block) * blockBytes, SEEK_SET);
        // (No buffer of the C library's own: the reads are whole blocks,
        // straight into the ring.)
        std::setvbuf(file, nullptr, _IONBF, 0);
#endif
        music_ = file;
        musicTrack_ = track;
        musicRate_ = header.rate;
        musicLeft_ = header.blocks - block;
#ifndef HLDS_CHILD
        musicFails_ = 0;
#endif
        musicSkipped_ = block * StereoMusic::kPairsPerBlock;
        const std::uint32_t pairs = header.pairs > musicSkipped_ ? header.pairs - musicSkipped_ : 0;
        // The ring filled first, then the ARM7 told: it begins on music.
        arm7Audio.musicPrepare();
#ifndef HLDS_CHILD
        if (inLongRing(track))
        {
            // (Its first piece alone, a quarter of a second or more: the
            // rest comes as it plays. All of it as a map's load ends: the
            // game is often saved the moment it begins. A piece the card
            // fails to give is tried again as it plays.)
            musicFill_.open(block, header.blocks);
            while (musicPiece(musicFill_.next(0)) && musicFillAll_)
            {
            }
            musicFillAt_ = Global::vblanks();
            musicShown_ = (musicGain() * mixer_.focus) >> 8;
            arm7Audio.musicOpen(longRing, MusicFill::kRingBlocks, header.rate, pairs, musicShown_);
            return;
        }
#endif
        for (std::uint32_t n = 0; n < kMusicRingBlocks && musicLeft_ != 0; ++n)
        {
            if (!musicBlock(musicRing + n * StereoMusic::kBlockWords))
                break;
        }
        musicShown_ = (musicGain() * mixer_.focus) >> 8;
        arm7Audio.musicOpen(musicRing, kMusicRingBlocks, header.rate, pairs, musicShown_);
    }

    /// The track's next block into the ring, at `slot`. False: not now. The
    /// file's end is the track's; a card error is not -- the block is tried
    /// again at the next frame, while the ring plays on, five times in all.
    bool Sound::musicBlock(std::uint16_t *slot)
    {
#ifndef HLDS_CHILD
        const bool open = musicFails_ == 0 || musicReopen();
#elif !HLDS_WITH(DECAY)
        constexpr bool open = true;
#endif
#if defined(HLDS_CHILD) && HLDS_WITH(DECAY)
        constexpr std::uint32_t kBytes = StereoMusic::kBlockWords * 2;
        const bool got = files::musicRead(music_->at, reinterpret_cast<std::uint8_t *>(slot), kBytes) == kBytes;
        music_->at += kBytes;
        if (got)
#else
#ifdef HLDS_CARD_TEST
        static bool once = false;
        const std::uint32_t next = arm7Audio.musicWritten();
        cardtest::failReads = next >= 200 ? 100 : next >= 40 && !once ? 1 : 0;
        const std::size_t got = open ? std::fread(slot, 2, StereoMusic::kBlockWords, music_) : 0;
        once = once || (next >= 40 && cardtest::failReads == 0);
        cardtest::failReads = 0;
        if (got == StereoMusic::kBlockWords)
#else
        if (open && std::fread(slot, 2, StereoMusic::kBlockWords, music_) == StereoMusic::kBlockWords)
#endif
#endif
        {
            DC_FlushRange(slot, StereoMusic::kBlockWords * 2);
            arm7Audio.musicWrote(1);
            --musicLeft_;
#ifndef HLDS_CHILD
            musicFails_ = 0;
#endif
            return true;
        }
#ifndef HLDS_CHILD
        const bool failed = !open || std::ferror(music_) != 0;
#ifdef HLDS_CARD_TEST
        cardtest::say(failed ? "music: read failed, blocks left" : "music: ends short, blocks left",
                      static_cast<int>(musicLeft_), musicFails_ + 1);
#endif
        if (failed && ++musicFails_ < 5)
            return false;
#endif
        musicLeft_ = 0;
        return false;
    }

#ifndef HLDS_CHILD
#ifdef HLDS_CARD_TEST
    /// (The track's reads that are to fail: one at its 40th block, and all of
    /// them from its 200th on.)
    static int musicFaults()
    {
        static bool once = false;
        const std::uint32_t next = arm7Audio.musicWritten();
        if (next >= 200)
            return 100;
        if (next < 40 || once)
            return 0;
        once = true;
        return 1;
    }
#endif

    /// A piece of the track into the long ring, read here. False: not now --
    /// and tried again as it plays, as a block of the short one is.
    HL_TWL_CODE bool Sound::musicPiece(const MusicFill::Piece &piece)
    {
        if (piece.bytes == 0)
            return false;
        const bool open = musicFails_ == 0 || musicReopen();
#ifdef HLDS_CARD_TEST
        cardtest::failReads = musicFaults();
#endif
        const bool got = open && CardLoader::read(music_, longRing + piece.ring, piece.bytes);
#ifdef HLDS_CARD_TEST
        cardtest::failReads = 0;
#endif
        return musicTook(piece.bytes, got);
    }

    /// The piece asked for has come, or not: the ARM7 told of the blocks that
    /// are whole with it.
    HL_TWL_CODE bool Sound::musicTook(std::uint32_t bytes, bool got)
    {
        if (got)
        {
            arm7Audio.musicWrote(musicFill_.took(bytes));
            musicLeft_ = musicFill_.left();
            musicFails_ = 0;
            return true;
        }
        // (All it asks for is in the file, whose length was looked at: a
        // short read is the card's error.)
        ++musicFails_;
#ifdef HLDS_CARD_TEST
        cardtest::say("music: read failed, blocks left", static_cast<int>(musicLeft_), musicFails_);
#endif
        if (musicFails_ >= 5)
            musicLeft_ = 0;
        return false;
    }

    /// The long ring kept filled, by the loader where there is one. A save's
    /// writes keep a slow card busy past their own end (a DSpico's: 0.4 s),
    /// and what the frame wants of it then waits: the card is left alone
    /// while one is being written, but with a second left to play.
    HL_TWL_CODE void Sound::musicFillTick(std::uint32_t reading, std::uint32_t written)
    {
        if (musicAsked_ >= 0)
        {
            const CardLoader::Answer answer = cardLoader.take(musicAsked_);
            if (answer == CardLoader::Answer::Pending)
                return;
            musicAsked_ = -1;
            musicTook(musicAskedBytes_, answer == CardLoader::Answer::Done);
            written = arm7Audio.musicWritten();
        }
        if (musicLeft_ == 0)
            return;
        const std::uint32_t ahead = written - reading;
        const std::uint32_t now = Global::vblanks();
        if (ahead >= kMusicSoon && (SaveGame::busy() || now - musicFillAt_ < kMusicFillGap))
            return;
        if (!cardLoader.up())
        {
            // (Read here, the frame would wait for the save's write.)
            if (SaveGame::cardInUse() && ahead >= 2)
                return;
            if (musicPiece(musicFill_.next(reading)))
                musicFillAt_ = now;
            return;
        }
        const MusicFill::Piece piece = musicFill_.next(reading);
        if (piece.bytes == 0)
            return;
        musicFillAt_ = now;
        if (musicFails_ != 0 && !musicReopen())
        {
            musicTook(0, false);
            return;
        }
#ifdef HLDS_CARD_TEST
        cardtest::loaderFails = musicFaults();
#endif
        musicAsked_ = cardLoader.ask(music_, longRing + piece.ring, piece.bytes);
        musicAskedBytes_ = piece.bytes;
    }

    /// The track's file opened again, at the next block: FatFs keeps an error
    /// on the file it met it in, and the C library does not seek to where it
    /// believes it is.
    bool Sound::musicReopen()
    {
        char name[16];
        musicFileName(musicTrack_, name, sizeof(name));
        std::FILE *file = std::fopen((global.gamePath("music/") + name).c_str(), "rb");
        if (file == nullptr)
            return false;
        std::fclose(music_);
        music_ = file;
        std::setvbuf(file, nullptr, _IONBF, 0);
        if (inLongRing(musicTrack_))
            return std::fseek(file, static_cast<long>(musicFill_.at()), SEEK_SET) == 0;
        const std::uint32_t block = musicSkipped_ / StereoMusic::kPairsPerBlock + arm7Audio.musicWritten();
        return std::fseek(file, static_cast<long>(sizeof(StereoHeader) + block * StereoMusic::kBlockWords * 2), SEEK_SET) == 0;
    }
#endif

    std::uint32_t Sound::musicPlayed() const
    {
#ifdef HLDS_CHILD
        if (musicLive_)
            return guest::demoMusicPlayed();
#endif
        return arm7Audio.musicRead();
    }

    void Sound::stopMusic()
    {
#ifdef HLDS_CHILD
        if (musicLive_)
        {
            guest::demoMusicStop();
            arm7Audio.musicStop();
            musicLive_ = false;
            musicTrack_ = -1;
            musicSkipped_ = 0;
            return;
        }
#endif
        if (music_ == nullptr)
            return;
        arm7Audio.musicStop();
#if defined(HLDS_CHILD) && HLDS_WITH(DECAY)
        files::musicClose();
#elif defined(HLDS_CHILD)
        std::fclose(music_);
#else
        // (Being read: the loader's until it is out of it, and closed then.)
        if (musicAsked_ >= 0)
            cardLoader.cancel(musicAsked_);
        else
            std::fclose(music_);
        musicAsked_ = -1;
#endif
        music_ = nullptr;
        musicTrack_ = -1;
        musicSkipped_ = 0;
    }

    void Sound::musicTick()
    {
        const DebugLog::Perf::CardWho cardWho("music");
#ifdef HLDS_CHILD
        if (musicLive_)
        {
            if (!guest::demoMusicTick(musicShown_))
                stopMusic();
            return;
        }
#endif
#ifndef HLDS_CHILD
        if (musicLate_ && cardLoader.idle())
        {
            musicLate_ = false;
            resumeMusic();
        }
#endif
        if (music_ == nullptr)
            return;
        // The ring kept full: a block may be written over once the ARM7 has
        // moved past it.
        const std::uint32_t reading = arm7Audio.musicRead() / StereoMusic::kPairsPerBlock;
        std::uint32_t written = arm7Audio.musicWritten();
        std::uint32_t most = kMusicRingBlocks;
#ifndef HLDS_CHILD
        if (inLongRing(musicTrack_))
        {
            musicFillTick(reading, written);
            written = arm7Audio.musicWritten();
            most = 0; // (none by the block)
        }
#endif
        // (The save thread in the middle of a write: read later, while two
        // blocks -- a sixth of a second -- are left to play; the frame would
        // wait for the card's write, a fifth of a second or more.)
        if (most != 0 && SaveGame::cardInUse() && written >= reading + 2)
            return;
        while (musicLeft_ != 0 && written < reading + most)
        {
            if (!musicBlock(musicRing + (written % kMusicRingBlocks) * StereoMusic::kBlockWords))
                break;
            ++written;
        }
        // The track is over once all of it has been played -- or, one that
        // ended short, all there was.
        bool over = arm7Audio.musicOver();
#ifndef HLDS_CHILD
        over = over || (musicLeft_ == 0 && reading >= written);
#endif
        if (over)
        {
#ifdef HLDS_CARD_TEST
            cardtest::say("music: over, blocks left, played", static_cast<int>(musicLeft_), static_cast<int>(arm7Audio.musicRead() / StereoMusic::kPairsPerBlock));
#endif
            stopMusic();
        }
    }

    void Sound::frame()
    {
        const std::uint32_t now = Global::vblanks();
        const int ms = clock_.ms(static_cast<std::int32_t>(now - lastVblank_));
        lastVblank_ = now;
        arm7Audio.frame();
        warningTick(ms);
        musicTick();
#ifdef HLDS_CARD_TEST
        cardtest::write();
#endif
        dspAudio.frame();
        // A DSP that has let the game down is done without from here on:
        // the music goes on the DS's way.
        if (extended_ && dspAudio.failed())
        {
            // (Said in the log, so that it is known to have happened.)
            if (std::FILE *log = perfLogging() ? std::fopen(global.dataPath("perf.txt").c_str(), "a") : nullptr)
            {
                std::fprintf(log, "dsp given up: ran short %lu times, %s\n", static_cast<unsigned long>(dspAudio.dry()),
                             dspAudio.up() ? "answering" : "not answering");
                std::fclose(log);
            }
            setDsp(false);
            // (The game's own rooms, then, until it is asked for again.)
            if (settings.roomEffects == kRoomEnhanced)
                settings.roomEffects = kRoomClassic;
        }
        // What has run its time is over: its voice is free again.
        fadeTick();
        const std::uint32_t ended = mixer_.tick(ms, paused_);
        for (int v = 0; v < Mixer::kVoices; ++v)
        {
            if (!((ended >> v) & 1))
                continue;
            if (voices_[v].handle != 0)
                arm7Audio.stop(voices_[v].handle);
            voices_[v] = Voice();
        }
        // A sound the ARM7 says has ended gives its voice back at once.
        // (A speaker's own voice is the speaker's to let go: speechTick.)
        for (int v = 0; v < Mixer::kVoices; ++v)
        {
            const MixVoice &mix = mixer_.voices[v];
            if (!mix.active || mix.leftMs < 0 || voices_[v].handle == 0 || arm7Audio.playing(voices_[v].handle))
                continue;
            if (mix.layer == SoundLayer::Voice && mix.tag >= 0 && mix.tag < kSpeakers)
                continue;
            voices_[v] = Voice();
            mixer_.stop(v);
        }
        if (clips_ == nullptr)
            return;
        SoundQueue &queue = game.heard;
        if (paused_)
        {
            queue.count = 0;
            return;
        }
        // (The ambient sounds' ramps move on in the game's time: not while
        // it is paused.)
        rampMs_ = rampMs_ + ms > 1000 ? 1000 : rampMs_ + ms;
        // Of the four looked at every so often -- the logic's marks and
        // ways, and below, the room and the loops -- one a frame at most: the
        // others, due as well, wait for the next. (The logic's put their
        // count back up in the frame they run: hldata::kMarksEveryMs.)
        const hldata::LogicWorld &logic = game.logic;
        bool timedFree = logic.marksDueMs <= logicMarksWas_ && logic.linksDueMs <= logicLinksWas_;
        logicMarksWas_ = logic.marksDueMs;
        logicLinksWas_ = logic.linksDueMs;
        // The room the player is in, looked at four times a second, as the
        // game does: for the DSP's echo, or the ARM7's rooms.
        roomDue_ -= ms;
        if (roomDue_ <= 0 && timedFree)
        {
            const DebugLog::Perf::Timed timed(DebugLog::Section::SndRoom);
            roomDue_ = 250;
            timedFree = false;
            roomTick();
        }
        {
            // (Timed apart, in a build that measures it: the sounds started.)
            const DebugLog::Perf::Timed started(DebugLog::Section::SndStart);
            for (int i = 0; i < queue.count; ++i)
            {
                const SoundEvent &event = queue.events[i];
                if (rampCount_ != 0 && (event.flags & kSoundLogic) && rampHeard(event))
                    continue; // (one whose pitch and volume move as it plays)
                if (event.flags & (kSoundSentence | kSoundSpoken))
                    say(event);
                else if (event.flags & kSoundLoopOff)
                    stopLoop(event.tag);
                else if (event.flags & kSoundLoopOn)
                    playLoop(event);
                else
                    playOnce(event);
            }
            queue.count = 0;
        }
        {
            const DebugLog::Perf::Timed speaking(DebugLog::Section::Speech);
            speechTick(ms);
        }
        focusTick(ms);
        // The loops, and whatever has a place, are looked at a few times a
        // second: each change is a message to the other processor.
        loopsDue_ -= ms;
        if (loopsDue_ <= 0 && timedFree)
        {
            const DebugLog::Perf::Timed timed(DebugLog::Section::SndLoops);
            loopsDue_ = 100;
            loopsTick();
            follow();
        }
        if (game.logic.musicRequest >= 0)
        {
            startMusic(game.logic.musicRequest);
            game.logic.musicRequest = -1;
        }
    }
} // namespace hlrt
