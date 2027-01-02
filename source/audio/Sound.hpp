#pragma once

#include "EngineObject.hpp"

// What is heard: the map's sounds in memory, played by the game's own sound
// program on the ARM7 (arm7/source/Audio.cpp, by way of Arm7Audio), in layers.
//
// A layer (HlSound.hpp) is a kind of sound: the player's own, the world's,
// the voice, the loops of a place, the menu. Each has its share of the
// thirteen voices and gives way in its turn (HlMixer.hpp has the rules), and
// each has a volume the player sets. The music is beside them: stereo, a
// ring the ARM7 plays round, read off the card as it plays. The room the
// player is in is the ARM7's (or, Enhanced, the DSi's DSP's: DspAudio).
//
// The clips are the map's cooked sounds where they already are in memory:
// the ARM7 is told where each is, and the hardware plays the ADPCM itself,
// loops and all. A sound is known by a token (a "handle").
//
// The game's shared code says what was heard and where (a SoundQueue); this
// turns each into a volume and a side by where the camera is, plays it, and
// goes on placing it as the camera moves. A map's sounds are read into
// memory when it loads, except the words of its spoken lines: those are
// long, said once, and read off the card as they are spoken.
//
// Sound data is played by the ARM7 straight out of main memory, so nothing
// here may be freed while a voice is still on it: unload() silences
// everything first.

#include <cstdint>
#include <cstdio>

#include "HlFrameClock.hpp"
#include "HlMixer.hpp"
#include "HlMouth.hpp"
#include "HlMusicFill.hpp"
#include "HlSoundRamp.hpp"
#include "HlUi.hpp"

namespace hlrt
{
    class Sound
    {
    public:
        /// Once, at start-up, before any map is loaded.
        void init();
        /// The loaded level's list of clips and what goes with it (small),
        /// taken early in the map's load, before the heap is broken up: with
        /// no list there is no sound at all. (load() takes it itself if this
        /// was not called.)
        void prepare();
        /// Read the loaded level's sounds. Call once the game is up. Each is
        /// read if it fits in what the heap has left above `keepBack` (what
        /// play is to have), the map's own things' sounds first; one that
        /// does not is read when it is first played, as room allows.
        void load(std::size_t keepBack = 0);
        /// Silence everything but the music, and let the level's sounds go.
        /// The music is held where it is until load() is called again.
        void unload();
        /// Every pass of the main loop: plays what the game has queued, keeps
        /// the loops and the spoken line going, and feeds the music.
        void frame();
        /// The program is leaving: nothing of the sound left running.
        void quit();
        /// The words of a match's last minute: read as a match with a time
        /// limit begins (if they are on the card; a console sent the game
        /// never has them), said, and let go of as it is left.
        void loadMatchWarning();
        void dropMatchWarning();
        void matchWarning();
        /// One of the menu's own sounds (hldata::kUiSound*).
        /// `volume` of 127 (the menu's own: 110, a little under the game).
        void ui(int which, int volume = 110); ///< (110: the menu's; the game's own at full)
        /// The volume settings have changed.
        void applyVolumes();
        /// The game stands still (the menu): the world, the voice, the loops
        /// and the music stop where they are, and go on from there when it
        /// does. The menu's own sounds are heard meanwhile.
        ///
        /// (A DS's sound channel cannot be stopped and taken up again: it
        /// is slowed to the slowest the hardware has, and silenced. Ten
        /// seconds of menu cost a sound a quarter of a second.)
        void setPaused(bool paused);
        /// The track that is playing (or held, while a map loads); -1: none.
        int musicTrack() const;
#ifndef HLDS_CHILD
        /// The title's track plays on over seconds of a busy card (a DSi's:
        /// the long ring).
        bool musicOverFiles() const;
#endif
        /// How far into it the music is, in milliseconds.
        std::uint32_t musicMs() const;
        /// The music put at `ms` into `track` (a save's: what was playing,
        /// from where it was); -1 for none.
        void setMusic(int track, std::uint32_t ms);
        /// While a map loads: music set now is only held, and taken up when
        /// this is let go (not begun under the load's card reads).
        void holdMusic(bool hold)
        {
            musicWaits_ = hold;
            if (hold)
                return;
#ifndef HLDS_CHILD
            musicFillAll_ = true;
            resumeMusic();
            musicFillAll_ = false;
#else
            resumeMusic();
#endif
        }

        /// On a DSi: the DSP is in use (the room, Enhanced).
        /// Whether the ARM7 took the sound on at the start (none plays if not).
        bool up() const { return up_; }
        bool extended() const { return extended_; }
        /// Switch the DSP's part on or off. Returns whether it is on (it
        /// cannot be, where there is no DSP).
        bool setDsp(bool on);
        /// The sound settings (Settings::roomEffects, outputMode) applied:
        /// the DSi's DSP for its rooms, or the ARM7's pipeline with the
        /// game's own (or none). Enhanced that the DSP cannot give falls
        /// back to the game's own.
        void applySoundMode();
        /// The speakers and the DSP lent to a home menu (HomePause.hpp), as
        /// the console leaves them; and taken back, as the settings say.
        void lend(bool lent);
        /// While the card is written (a save): on a DSi the ARM7 does the
        /// writing, and is held up by it -- so the sound plays straight from
        /// its channels, without the pipeline (no room, no music) until it
        /// is let go. Nested holds count.
        void holdPipeline(bool hold);

        int loaded() const { return loaded_; }
        /// How a map's sounds came to be loaded or not (perf.txt): at its
        /// load, and since, those read when first played.
        struct LoadStats
        {
            bool tableFailed = false; ///< no memory for the list of clips: no sound at all
            int kept = 0;             ///< sounds the map plays, to be loaded
            int loaded = 0;
            int skippedRoom = 0;      ///< not tried: too little left in the heap
            int failed = 0;           ///< tried, and could not be read or had no memory
            int lateSkippedRoom = 0;  ///< read when first played: too little left
            int lateFailed = 0;       ///< ... tried, and not read
            int inPak = 0;            ///< not in memory, kept in the Expansion Pak
            int twinsInPak = 0;       ///< ... of them, with their better copy there too
#ifndef HLDS_CHILD
            int letGo = 0;            ///< let go since, for room (letGoOne)
#endif
        };
        const LoadStats &loadStats() const { return stats_; }
        /// How many voices each layer has just now (for the readout).
        int voicesOf(hldata::SoundLayer layer) const { return mixer_.count(layer); }
        int bytes() const { return bytes_; }
        /// A DS short of memory (room::shed): one of the map's sounds that
        /// nothing is playing let go, the one begun longest ago -- read again
        /// when it is next played, if there is room then; else not heard.
        /// False if there is none to let go. (Not sent the game.)
#ifndef HLDS_CHILD
        bool letGoOne();
#endif

        /// Pairs of the track played since it started (or was taken up).
        std::uint32_t musicPlayed() const;

        /// How far open the mouth of actor `actor` is (the game's mouthopen:
        /// 0 shut, 64 and over as far as it goes) -- as loud as the word it
        /// is saying is now. 0 for one saying nothing.
        int mouthOf(int actor) const;
        /// Whether actor `actor` is saying something, or was until less
        /// than a second ago (kSpokenHoldMs): ModelDraw keeps their face
        /// fine while they talk, and the pauses between sentences do not
        /// make it flicker.
        bool speaking(int actor) const;
        /// Whether anyone is, or was a moment ago (the dialogue's focus
        /// follows it, on or off).
        bool anyoneSpeaking() const { return focus_.holdMs > 0; }

    private:
        struct Clip
        {
            std::uint8_t *data = nullptr; ///< the ADPCM; null if not in memory
            /// Another's memory (a console sent the game: the group's base),
            /// not freed with the map.
            bool shared = false;
            std::uint32_t bytes = 0;
            std::uint32_t loopWord = hldata::kSoundNoLoop;
            std::uint16_t rate = 0;
            /// When it was last begun (stamp(); in the padding beside
            /// `rate`): which of the map's goes first, when one must.
            mutable std::uint16_t playedAt = 0;
            std::uint32_t ms = 0; ///< how long it lasts
            /// Whether it goes round (from loopWord: a channel's loop start
            /// is sixteen bits of words).
            bool loops() const
            {
                return data != nullptr && loopWord != hldata::kSoundNoLoop && loopWord < bytes / 4 &&
                       loopWord < 0xFFFF;
            }
        };
        /// A voice of the mixer's, as it is being played.
        struct Voice
        {
            std::uint16_t handle = 0;
            bool placed = false;      ///< it has a place: it is put there again as the camera moves
            hldata::fx pos[3] = {0, 0, 0};
            std::uint8_t volume = 0;  ///< as loud as it is at its source
            std::int16_t radius = 0;
            std::uint8_t shown = 0;   ///< what the ARM7 was last told: how loud, and where
            std::uint8_t pan = 64;
            std::uint16_t rate = 1024; ///< how fast it is played (1024 is as recorded)
            std::uint16_t hz = 11025;  ///< what it was recorded at
#ifndef HLDS_CHILD
            /// The samples it plays (the ARM7 reads them while it does):
            /// what may not be let go (clipInUse).
            const std::uint8_t *data = nullptr;
#endif
        };
        /// Someone speaking: the words of their line still to come, the one
        /// in the air, and the next, read off the card while that one is
        /// said. Three may speak at once (Mixer's voice share).
        struct Speech
        {
            std::uint16_t words[32]; ///< into the level's SentenceWords
            int count = 0;
            int at = 0;
            int volume = 127;
            int pitch = 100;
            /// The line's own loudness (SentenceRecord), and the word in the
            /// air's and the queued one's pitch and loudness (SentenceWord),
            /// for a line whose pitch and volume move as it is said.
            std::uint8_t lineVolume = 127;
            std::uint8_t wordPitch = 100, wordVolume = 100, chainPitch = 100, chainVolume = 100;
            bool placed = false;
            /// A word of a scene said on its speaker's voice (kSoundSpoken),
            /// as a line of one: `one`, not the level's SentenceWords.
            bool spoken = false;
            hldata::SentenceWord one{};
            bool own = false; ///< the player's own (the suit's): kSoundOwn
            hldata::fx pos[3] = {0, 0, 0};
            /// Where it is said from, from where its speaker stands: it goes
            /// where they go as it is said (speakerFollow).
            hldata::fx lift[3] = {0, 0, 0};
            std::int16_t radius = 0;
            /// How long the word in the air has still to be said (the time
            /// the line has left: speechLeftMs).
            std::int32_t restMs = 0;
            Clip clip[2];            ///< read off the card: [cur] in the air, the other the next
            int cur = 0;
            int ahead = -1;          ///< the sound the other one holds, or -1
            bool fetchLater = false; ///< the next word is still to be read ahead: a save was using the card
            int voice = -1;
            std::int32_t leftMs = 0;  ///< the word's time; heard, only in case its end is never heard
            std::int32_t cutMs = 0;   ///< > 0: the word is cut off this much on (SentenceWord::end)
            std::uint32_t born = 0;
            // The next word, queued behind this one on its channel
            // (Arm7Audio::chain) to begin the moment it ends.
            std::uint16_t chained = 0;
            int chainBuffer = -1;     ///< its clip buffer (-1: one of the map's own)
            std::int32_t chainMs = 0;
            int chainLoud = 0;
            std::uint16_t chainRate = 1024;
            const std::uint8_t *chainData = nullptr; ///< its ADPCM (for the mouth, as it begins)
            std::uint32_t chainBytes = 0;
            std::uint16_t chainHz = 0;
            /// Who says it (an actor's number; -1 nobody's: the suit, the
            /// announcements), and how far open their mouth is as it is said
            /// (HlMouth.hpp): the word in the air read up to where its
            /// playing has got, `played` thousandths of a sample at `speed`
            /// of them a millisecond.
            std::int16_t actor = -1;
            hldata::MouthMeter mouth;
            std::uint32_t played = 0;
            std::uint32_t speed = 0;
            /// Once its sentence is over, how much longer `actor` still
            /// counts as speaking (speaking()).
            std::int32_t holdMs = 0;
            bool busy() const { return leftMs > 0 || at < count; }
        };
        static constexpr int kSpeakers = 4; ///< on a DSi; a DS has the first three (Mixer::fourSpeak)
        static constexpr std::int32_t kSpokenHoldMs = 1000;
        static constexpr int kMaxSounds = 1012; ///< of a map's, at most (no map has near as many)
        static constexpr int kMaxSpoken = 32;
        static constexpr int kLoops = 8; ///< loops of a place at once, where there are voices

        /// `most`: the most its samples may take (more: not read, and
        /// `tooBig` says so).
        bool readClip(const char *name, Clip &clip, std::size_t most = ~std::size_t(0), bool *tooBig = nullptr);
#ifdef HLDS_CHILD
        /// The group's base's copy, if it has one (net/GuestLoad.hpp).
        bool borrowClip(const char *name, Clip &clip);
#endif
    public:
#ifdef HLDS_CHILD_VRAMSOUND
        /// A test (HLDS_CHILD_VRAMSOUND): whether the ARM7's channels play a
        /// sound out of video memory given to the ARM7 (bank D, at its
        /// 0x06020000) as they do out of main memory. The menu's first sound
        /// is copied there, and the two are played in turn, a second apart,
        /// `rounds` times: a recording of the sound says if they differ.
        void vramTest(int rounds);
#endif
    private:
        void place(const hldata::fx *pos, int volume, int radius, int &outVolume, int &outPan) const;
        int start(hldata::SoundLayer layer, const Clip &clip, int volume, int pan, bool loop, int tag = -1,
                  int pitch = 100);
        /// Let a voice go without a click: it is taken off the mixer at
        /// once and brought to silence over a few frames on the channel
        /// kept back for that (HlMixer.hpp).
        void retire(int voice);
        void fadeTick();
        void killFading();
        void playLoop(const hldata::SoundEvent &event);
        void stopLoop(int tag);
        void releaseWord(Speech &speech, int which);
        /// Its word `k`, as the game's marks have it said.
        const hldata::SentenceWord &wordAt(const Speech &speech, int k) const;
        /// About how long it has still to be said: the word in the air's
        /// rest, the one queued, and those to come (as long as they are, if
        /// in memory; else a word's usual length).
        std::int32_t speechLeftMs(const Speech &speech) const;
        /// Where a line of `actor`'s is said from, from where they stand.
        void speakerLift(Speech &speech, int actor);
        /// Each line of someone's moved to where they are now.
        void speakerFollow();
        void readAhead(Speech &speech, int index);
        void fetchNext(Speech &speech);
        void chainNext(Speech &speech);
        void stop(int voice);
        /// `tag`: whose move sound it is (stopLoop cuts it), or -1.
        /// The voice it is on, or -1.
        int playOnce(const hldata::SoundEvent &event, int tag = -1);
        /// The speaker saying it, or -1.
        int say(const hldata::SoundEvent &event);
        void speechTick(int ms);
        /// A word begins to be said: its mouth read from its start, going
        /// on from the last word's if the sentence goes on.
        static void mouthBegin(Speech &speech, const std::uint8_t *data, std::uint32_t bytes, std::uint16_t hz, int rate);
        void loopsTick();
        void follow();
        /// Track `track` begun, `skip` stereo pairs in (only music taken up
        /// again where it was put down starts anywhere but its beginning).
        void startMusic(int track, std::uint32_t skip = 0);
        void stopMusic();
        void musicTick();

        bool up_ = false;
        bool paused_ = false;
        Clip *clips_ = nullptr;
        int count_ = 0;
        /// The sounds of weapons the map has not (kSoundLazy): a byte a
        /// sound, 1 for those. Each is read out of the common archive when
        /// it is first played, into one of a few places, the one played
        /// longest ago (and over) given up for it.
        std::uint8_t *lazy_ = nullptr;
        /// Left free past a clip copied in from the Expansion Pak while
        /// playing: a few at once (lazySlots), each let go when it is over.
        static constexpr std::size_t kPakLateKeep = 64 * 1024;
        /// ... and what there must be for a word read off the card. Less than
        /// what a map's sounds leave of a DS's heap (main.cpp's kPlayReserve):
        /// with more, nobody would say a thing in a map that fills it.
        static constexpr std::size_t kWordRoom = 112 * 1024;
        /// (Twice as many with an Expansion Pak: lazySlots.)
        static constexpr int kLazyClips = 8;
        int lazyClip_[kLazyClips] = {-1, -1, -1, -1, -1, -1, -1, -1};
        std::uint32_t lazyPlayed_[kLazyClips] = {};
        void lazyTouch(int sound);
        int lazySlots() const { return pak_ != nullptr ? kLazyClips : kLazyClips / 2; }
        /// A word to be said and no room to read it in: the lazily read
        /// clip played longest ago, and over, let go (a voice comes before
        /// an effect). False if there was none to let go.
        bool lazyLetGo();
#ifndef HLDS_CHILD
        /// Whether `data` is being played: by a voice, one fading out, or
        /// queued behind a word. (Its time alone does not say: a loop's
        /// goes on.)
        bool clipInUse(const std::uint8_t *data) const;
        /// The time playedAt counts in: sixteen vertical blanks (a quarter
        /// of a second; round in four and a half hours).
        static std::uint16_t stamp();
        /// In load() and unload(): nothing let go for room meanwhile.
        bool loading_ = false;
#else
        /// (The child keeps no track: its reads when first played wait for
        /// a clip's time, and are none of the map's loops.)
        bool clipInUse(const std::uint8_t *) const { return false; }
#endif
        /// With an Expansion Pak (a DS's GBA slot): where in it each of the
        /// map's sounds not in memory is kept -- its SoundHeader, then its
        /// samples -- or null. Taken from it when played instead of off the
        /// card, which is quicker and asks for less room (lateRoom).
        const std::uint8_t **pak_ = nullptr;
        /// ... and, beside it, its better copy (a DSi's: SoundRef::twin), if
        /// it has one, played instead when there is the room for it.
        const std::uint8_t **pakTwin_ = nullptr;
        int pakCount_ = 0;
        void keepInPak();
        /// One sound file of the map's (or the common archive's) into the
        /// Pak: its header and samples; null if not there or the Pak is full.
        const std::uint8_t *readIntoPak(const char *name);
        /// The copy of sound `index` to play from the Pak: the better one if
        /// the heap has room for it, else the DS's; null if neither.
        const std::uint8_t *pakCopy(int index) const;
        /// Sound `index` of the map into `clip`: from the Pak, or the card.
        bool readLate(int index, Clip &clip);
        /// Sound `index`'s record, whole (LevelView::sound): a common one's
        /// name made from its stem in the common archive's
        /// kCommonStemsFile, not from a table in the program -- a DS has
        /// not the room for that. While a map's sounds are read, through a
        /// window of the file kept open (stemsOpen); else a record at a
        /// time. (A Download Play child, which has no card, has the table.)
        hldata::SoundRef refOf(int index);
        bool stemOf(int index, char *stem);
        void stemsOpen();
        void stemsClose();
        static constexpr int kStemWindow = 8; ///< (of 40 bytes: the 320 of ten of 32 before)
        std::FILE *stemsFile_ = nullptr;
        int stemsFirst_ = -1;
        int stemsHave_ = 0;
        char stems_[kStemWindow][hldata::kCommonStemBytes] = {};
        /// Whether the heap has room to read sound `index` while playing.
        /// (`word`: one of a spoken line's, let go as soon as it is said.)
        bool lateRoom(int index, bool word = false) const;
        LoadStats stats_;
        bool prepared_ = false;
        bool *kept_ = nullptr; ///< between prepare() and load(): which are the map's
        int loaded_ = 0;
        int bytes_ = 0;
        Clip ui_[hldata::kUiSoundCount];
        Clip warning_[hldata::kMatchWarningWords];
        int warningAt_ = -1;  ///< the word to say next; -1: none
        int warningMs_ = 0;   ///< until then
        void warningTick(int ms);
        void roomTick();
        void holdMusic();
        void resumeMusic();
        bool extended_ = false;
        int roomDue_ = 0;
        // The logic's own timed counts last frame (frame()): one gone up is
        // one that ran this frame.
        std::int32_t logicMarksWas_ = 0, logicLinksWas_ = 0;
        int room_ = 0; ///< the room the ARM7 was last told
        int held_ = 0; ///< holdPipeline's count
        bool lent_ = false; ///< lend()
        int dsiHz_ = 0; ///< the DSi's speakers' rate, in kHz (0: not yet set)
        void sendMode();
        hldata::Mixer mixer_;
        /// The dialogue focus (HlMixer.hpp): where it is, and the music's
        /// loudness the ARM7 was last told (0..256).
        hldata::DialogueFocus focus_;
        int musicShown_ = -1;
        void focusTick(int ms);
        Voice voices_[hldata::Mixer::kVoices];
        std::uint32_t lastVblank_ = 0;
        /// The time between frames, exact over any run of them (a vblank is
        /// 16 2/3 ms: rounded each frame on its own, sound ran 2% fast).
        hldata::FrameClock clock_;
        int loopsDue_ = 0;

        /// Voices on their way out: their tokens, and how loud they still
        /// are.
        struct Fading
        {
            std::uint16_t handle = 0;
            std::uint8_t level = 0;
#ifndef HLDS_CHILD
            const std::uint8_t *data = nullptr; ///< (still played until it is gone)
#endif
        };
        static constexpr int kFading = 2;
        Fading fading_[kFading];
        Speech speech_[kSpeakers];
        std::uint32_t speechClock_ = 0;
        /// A bit a logic record: a sound that is switched on but does not go
        /// round has been played, and is not played again until it has been
        /// switched off.
        std::uint32_t *played_ = nullptr;
        /// An ambient_generic whose pitch and volume move as it plays
        /// (hldata::AmbientRamp), one a map's at most a dozen or so: which
        /// logic record, what its logic last said, and whether it is heard
        /// (switched on, or still winding down or fading out).
        struct Ramped
        {
            std::uint16_t logic = 0;
            bool running = false;
            bool sounding = false;
            hldata::AmbientRamp ramp{};
            hldata::AmbientRampState state;
            // One played once: what it played (to play again), and on
            // which voice, or by which speaker, while it is still that one's
            // (its token, or its line's `born`).
            hldata::SoundEvent heard;
            std::int8_t voice = -1, speech = -1;
            std::uint32_t mark = 0;
        };
        // (None in a DS guest, for its room: its ambient sounds and fans'
        // hums are heard at one pitch and volume -- hldata::fullGuest().)
        Ramped *ramps_ = nullptr; ///< by logic record, in order
        int rampCount_ = 0;
        int rampMs_ = 0; ///< the game's time since they were last moved on
        void rampsMake();
        bool rampNow(int logic, int &ramped, bool &on, int &volume, int &pitch) const;
        Ramped *rampOf(int logic);
        void rampsTick();
        bool rampHeard(const hldata::SoundEvent &event);
        void rampPlay(Ramped &r);
        void rampTell(Ramped &r);
        void rampHush(Ramped &r);

        // The music (the ARM7's way: its stereo file, in blocks).
#if defined(HLDS_CHILD) && HLDS_WITH(DECAY)
        // (A console sent Decay: from its SD card, where a mission's track is
        // with its map -- net/GuestFiles.hpp.)
        struct MusicFile
        {
            std::uint32_t at = 0; ///< the next block's place
        };
        MusicFile musicFile_;
#else
        using MusicFile = std::FILE;
#endif
        MusicFile *music_ = nullptr;
        std::uint32_t musicLeft_ = 0;    ///< blocks of the file not yet read
        std::uint32_t musicRate_ = 23802; ///< the track's (its stereo file's) rate
        int musicTrack_ = -1;
        std::uint32_t musicHeldMs_ = 0;  ///< how far in it was when it was put down
        std::uint32_t musicSkipped_ = 0; ///< pairs of the track before where it was taken up
        bool musicHeld_ = false;
        bool musicWaits_ = false; ///< holdMusic
        bool musicLive_ = false;  ///< a demo's track, from the host as it is played (guest::demoMusicStart)
        bool musicBlock(std::uint16_t *slot);
#ifndef HLDS_CHILD
        bool musicReopen();
        /// The long ring's (a DSi whose card is not the ARM9's to read):
        /// a piece of some four blocks, on the card's sectors.
        hldata::MusicFill musicFill_;
        std::uint32_t musicFillAt_ = 0; ///< (the VBlank count at the last piece)
        bool musicFillAll_ = false;     ///< a map's load is ending: all of the ring at once
        bool musicPiece(const hldata::MusicFill::Piece &piece);
        bool musicTook(std::uint32_t bytes, bool got);
        /// Its piece the loader is reading (data/CardLoader.hpp), or -1.
        int musicAsked_ = -1;
        std::uint32_t musicAskedBytes_ = 0;
        /// A track put down as it was to begin: a piece of the last one is
        /// still being read into the ring. Taken up once that is over.
        bool musicLate_ = false;
        void musicFillTick(std::uint32_t reading, std::uint32_t written);
        int musicFails_ = 0; ///< times in a row its next block could not be read
#endif
    };

    HL_ENGINE_OBJECT(Sound, sound);
} // namespace hlrt
