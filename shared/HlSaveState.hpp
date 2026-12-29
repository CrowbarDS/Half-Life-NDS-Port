#pragma once

// The whole state of the map the player is in, for a save: every door,
// trigger and train as it is, every actor where it stands and what it is
// doing, what is in flight, the marks on the walls, the player themselves.
//
// It is laid over a map that has just been started afresh: the map's own
// data (what the level file holds) is never in a save, only what has
// changed since it began. So a save is of one map: how many of everything
// it has is in the state's heading, and laid over any other it is refused.
// The same map converted again keeps its doors, its people and the rest in
// their order, so a state of it is laid over all the same, less the little
// that points into what a conversion makes (detail::settleConverted).
//
// Written with yas, a field at a time, and not as the structures lie in
// memory: a pointer is never written (a field is, only by its type), the
// file is the same from the PC's tests and from the console, and there is
// no padding in it. What that way of writing would otherwise risk -- a
// field added to the game and forgotten here -- cannot happen: the fields
// are not listed here at all, each structure is taken apart whole
// (HlFields.hpp), and one whose count of fields has changed does not build.
//
// yas says a bad archive by throwing, and the console is built without
// exceptions: so nothing is read that has not first been shown to be this
// build's own writing -- the heading's fingerprint of every structure's
// layout, the map's counts, and the exact length all that implies. (And the
// save it lies in is checksummed whole: HlSave.hpp.)
//
// std-only and inline: the host tests run it (test_savestate).

#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>

#include "HlYas.hpp"

#include "HlFields.hpp"
#include "HlLamp.hpp"
#include "HlMonsters.hpp"
#include "HlSave.hpp"
#include "HlTransition.hpp"
#include "HlView.hpp"

namespace hldata
{
    // How many fields each has. (Wrong, it does not build: the compiler
    // says how many there are.)
    HL_FIELDS(BrushState, 6);
    HL_FIELDS(LogicState, 12);
    HL_FIELDS(LogicEvent, 6);
    // (Opposing Force's mortars' match, laser firing and team triggers,
    // They Hunger's camera glide, and a mounted gun's round told the others
    // in a match: Unsaved. Whom Lock-On holds is too, and is no part of a
    // child's.)
#ifdef HLDS_CHILD
    inline constexpr int kLogicFields = 82;
#else
    inline constexpr int kLogicFields = 83;
#endif
    HL_FIELDS(LogicWorld,
              kLogicFields + (HLDS_WITH(OPFOR) ? 3 : 0) + (HLDS_WITH(HUNGER) ? 1 : 0) + (HLDS_WITH(DECAY) ? 4 : 0));
    HL_FIELDS(LogicWorld::LockSaid, 2);
    HL_FIELDS(LogicWorld::LockWait, 6);
    HL_FIELDS(Hull, 4);
    HL_FIELDS(MoverHull, 11);
    HL_FIELDS(LadderVolume, 3);
#if HLDS_WITH(OPFOR)
    HL_FIELDS(ActorState, 73); // (its glow shell: Unsaved)
#else
    HL_FIELDS(ActorState, 72);
#endif
    HL_FIELDS(Projectile, 6);
    HL_FIELDS(Effect, 8);
    HL_FIELDS(Gib, 10);
    HL_FIELDS(Decal, 9);
    HL_FIELDS(Piece, 14);
#if HLDS_WITH(OPFOR)
    HL_FIELDS(ActorWorld, 46); // (its voltigores' pieces and old allies' guns: Unsaved)
#else
    HL_FIELDS(ActorWorld, 44);
#endif
    HL_FIELDS(Inventory, 12);
#if HLDS_WITH(OPFOR)
    HL_FIELDS(RopeKeys, 7);
    HL_FIELDS(PlayerState, 47 + (HLDS_WITH(DECAY) ? 1 : 0)); // (the grapple's hold, the rope's keys: Unsaved; the keys kept apart, mapState)
#else
    HL_FIELDS(PlayerState, 45 + (HLDS_WITH(DECAY) ? 1 : 0));
#endif
    HL_FIELDS(ViewState, 8);
    HL_FIELDS(WeaponState, 26);
    HL_FIELDS(LampState, 2);
    HL_FIELDS(ArrivalVisitor, 8);
    HL_FIELDS(Arrival, 18);
    HL_FIELDS(ArrivalOld, 18);
    HL_FIELDS(ArrivalCarry, 4);
    HL_FIELDS(ConsoleKept, 5);
    HL_FIELDS(SuitVoice, 4);
#if HLDS_WITH(HUNGER)
    HL_FIELDS(LogicWorld::CameraGlide, 2);
#endif

    namespace detail
    {
        inline constexpr std::size_t kStateFlags = yas::mem | yas::binary | yas::no_header;

        /// Fields left out of what is written or read, by where they lie
        /// and how big they are -- any that lies within one: how a state
        /// written before some fields were added is read (see skipNewer),
        /// and the places of an array no save keeps.
        struct Skips
        {
            static constexpr int kMost = 20;
            const void *at[kMost] = {};
            std::size_t size[kMost] = {};
            int count = 0;
            void add(const void *where, std::size_t bytes)
            {
                if (count == kMost)
                    return; // (never: mapState adds at most 16)
                at[count] = where;
                size[count++] = bytes;
            }
            bool has(const void *where, std::size_t bytes) const
            {
                const auto *from = static_cast<const char *>(where);
                for (int i = 0; i < count; ++i)
                {
                    const auto *start = static_cast<const char *>(at[i]);
                    if (from >= start && from + bytes <= start + size[i])
                        return true;
                }
                return false;
            }
        };

        // Each archive says what it is to the code that differs by it (the
        // minds: HlAiSave.hpp): whether it is gathering what is there to be
        // written or measured (kGathers), or reading it back (kReads).

        /// Writes each value.
        struct StateOut
        {
            static constexpr bool kGathers = true, kReads = false;
            yas::mem_ostream os;
            yas::binary_oarchive<yas::mem_ostream, kStateFlags> ar{os};
            Skips skips;
            template <class T>
            void value(T &v)
            {
                ar &v;
            }
        };
        /// Reads each value.
        struct StateIn
        {
            static constexpr bool kGathers = false, kReads = true;
            yas::mem_istream is;
            yas::binary_iarchive<yas::mem_istream, kStateFlags> ar{is};
            Skips skips;
            StateIn(const std::uint8_t *bytes, std::size_t size) : is(bytes, size) {}
            template <class T>
            void value(T &v)
            {
                ar &v;
            }
        };
        /// Reads and writes nothing: adds up how long it would be, and
        /// makes a fingerprint of the order and the sizes of it all.
        struct StateMeasure
        {
            static constexpr bool kGathers = true, kReads = false;
            std::uint32_t bytes = 0;
            std::uint32_t print = 2166136261u;
            Skips skips;
            template <class T>
            void value(T &)
            {
                bytes += sizeof(T);
                print = (print ^ static_cast<std::uint32_t>(sizeof(T) + (std::is_signed_v<T> ? 16 : 0))) * 16777619u;
            }
        };

        /// Writes each value as it lies (yas's binary, little-endian, without
        /// a header, writes each as its bytes: the same bytes StateOut
        /// makes), a buffer's worth at a time to `sink` -- a map's state put
        /// on the card without all of it in memory at once. A CRC of all of
        /// it is kept as it goes. `ok` false: the sink failed (and nothing
        /// more is sent).
        struct StreamOut
        {
            static constexpr bool kGathers = true, kReads = false;
            using Sink = bool (*)(void *context, const std::uint8_t *bytes, std::size_t size);
            Sink sink = nullptr;
            void *context = nullptr;
            std::uint8_t *buffer = nullptr;
            std::size_t capacity = 0, used = 0;
            std::uint32_t crc = kCrcStart;
            std::uint32_t written = 0;
            bool ok = true;
            Skips skips;
            // (Out of line, as get: each value is a call, not a copy loop.)
            [[gnu::noinline]] void put(const void *data, std::size_t size)
            {
                const auto *bytes = static_cast<const std::uint8_t *>(data);
                while (size > 0 && ok)
                {
                    if (used == capacity)
                        flush();
                    const std::size_t take = size < capacity - used ? size : capacity - used;
                    std::memcpy(buffer + used, bytes, take);
                    used += take;
                    bytes += take;
                    size -= take;
                }
            }
            bool flush()
            {
                if (ok && used > 0)
                {
                    crc = crc32Update(crc, buffer, used);
                    written += static_cast<std::uint32_t>(used);
                    // (No sink: into memory, the buffer all there is -- more
                    // than fits is a failure, not a flush.)
                    ok = sink != nullptr && sink(context, buffer, used);
                }
                used = 0;
                return ok;
            }
            template <class T>
            void value(T &v)
            {
                put(&v, sizeof(T));
            }
        };
        /// Reads each value, a buffer's worth at a time from `source` (what
        /// StreamOut wrote, or StateOut). `ok` false: it ran out, or the
        /// source failed -- and what is read after is nothing.
        struct StreamIn
        {
            static constexpr bool kGathers = false, kReads = true;
            /// Up to `most` bytes into `bytes`; how many (0: no more).
            using Source = std::size_t (*)(void *context, std::uint8_t *bytes, std::size_t most);
            Source source = nullptr;
            void *context = nullptr;
            std::uint8_t *buffer = nullptr;
            std::size_t capacity = 0, have = 0, at = 0;
            std::uint32_t crc = kCrcStart;
            bool ok = true;
            Skips skips;
            [[gnu::noinline]] void get(void *data, std::size_t size)
            {
                auto *bytes = static_cast<std::uint8_t *>(data);
                while (size > 0)
                {
                    if (at == have)
                    {
                        have = ok && source != nullptr ? source(context, buffer, capacity) : 0;
                        at = 0;
                        if (have == 0)
                        {
                            ok = false;
                            std::memset(bytes, 0, size);
                            return;
                        }
                        crc = crc32Update(crc, buffer, have);
                    }
                    const std::size_t take = size < have - at ? size : have - at;
                    std::memcpy(bytes, buffer + at, take);
                    at += take;
                    bytes += take;
                    size -= take;
                }
            }
            template <class T>
            void value(T &v)
            {
                get(&v, sizeof(T));
            }
        };

        /// The two, straight into and out of memory: `size` bytes there are,
        /// no more.
        inline StreamOut memoryOut(std::uint8_t *at, std::size_t size)
        {
            StreamOut out;
            out.buffer = at;
            out.capacity = size;
            return out;
        }
        inline StreamIn memoryIn(const std::uint8_t *at, std::size_t size)
        {
            StreamIn in;
            in.buffer = const_cast<std::uint8_t *>(at); // (read from, never written)
            in.capacity = size;
            in.have = size;
            return in;
        }

        /// One thing, by what it is: a number or a switch is a value; an
        /// array is each of its elements; a structure is each of its
        /// fields; and a pointer is not state at all -- it is to the map's
        /// own data, or to an array that is dealt with by whoever owns it --
        /// nor is what is Unsaved.
        template <class A, class T>
        void stateField(A &a, T &v)
        {
            if (a.skips.has(&v, sizeof(T)))
                return;
            if constexpr (std::is_pointer_v<T> || std::is_member_pointer_v<T> || std::is_function_v<T> ||
                          kIsUnsaved<T>)
            {
            }
            else if constexpr (std::is_array_v<T>)
            {
                for (auto &element : v)
                    stateField(a, element);
            }
            else if constexpr (std::is_enum_v<T>)
            {
                auto under = static_cast<std::underlying_type_t<T>>(v);
                a.value(under);
                v = static_cast<T>(under);
            }
            else if constexpr (std::is_arithmetic_v<T>)
            {
                a.value(v);
            }
            else
            {
                eachField(v, [&](auto &field) { stateField(a, field); });
            }
        }

        template <class A, class T>
        void stateArray(A &a, T *first, int count)
        {
            for (int i = 0; first != nullptr && i < count; ++i)
                stateField(a, first[i]);
        }

        /// What was added to a map's state for games between consoles (save
        /// version 7): a state written before it, and so without these, is
        /// read as if they were not there, and they keep what they began
        /// with.
        inline void skipNewer(Skips &skips, LogicWorld &w)
        {
            skips.add(&w.sharing, sizeof(w.sharing));
            skips.add(&w.struck, sizeof(w.struck));
            skips.add(&w.struckCount, sizeof(w.struckCount));
        }
        inline void skipNewer(Skips &skips, ActorWorld &actors)
        {
            skips.add(&actors.shared, sizeof(actors.shared));
            skips.add(&actors.wanted, sizeof(actors.wanted));
        }

        /// How old the layout of a map's state is: as this build writes it;
        /// as save version 12 wrote it, before what the game keeps of the
        /// player's drowning, armour and suit, a fade's colour, a moving
        /// camera's glide, a quick clip and which marks are the map's were
        /// kept (skipCarried: they keep what they began with); as before the
        /// doors' and buttons' places in their lines were kept (8 Dec 2026,
        /// LogicWorld::LockSaid's waits, which keep what they began with);
        /// as save version 6 had it, before the fields skipNewer leaves out
        /// too.
        inline constexpr int kStateNow = 0, kStateBeforeCarried = 1, kStateBeforePlaces = 2, kStateV6 = 3,
                             kStateAges = 4;

        /// What a state of save version 12 or before has none of (each
        /// actor's quick clip is left out one actor at a time: mapState).
        inline void skipCarried(Skips &skips, LogicWorld &w, PlayerState &player)
        {
            skips.add(&w.fadeColour, sizeof(w.fadeColour));
#if HLDS_WITH(HUNGER)
            skips.add(&w.cameraGlide, sizeof(w.cameraGlide));
#endif
            if (w.actors != nullptr)
                skips.add(&w.actors->decalRecord, sizeof(w.actors->decalRecord));
            skips.add(&player.armorTenths, sizeof(player.armorTenths));
            skips.add(&player.suit, sizeof(player.suit));
            skips.add(&player.drownOwed, sizeof(player.drownOwed));
            skips.add(&player.drownBackMs, sizeof(player.drownBackMs));
        }

        /// All of a map's state, through `a`, laid out as of `age`.
        template <class A>
        void mapState(A &a, LogicWorld &w, PlayerState &player, int age = kStateNow)
        {
            const bool carried = age < kStateBeforeCarried;
            if (!carried)
                skipCarried(a.skips, w, player);
            if (age >= kStateBeforePlaces)
                a.skips.add(&w.lockSaid.waits, sizeof(w.lockSaid.waits));
            if (age >= kStateV6)
                skipNewer(a.skips, w);
            stateField(a, w);
            stateArray(a, w.states, w.recordCount);
            stateArray(a, w.brushStates, w.brushCount);
            stateArray(a, w.movers, w.brushCount);
            stateArray(a, w.cornerState, w.cornerCount);
            if (w.world != nullptr)
                stateArray(a, w.ladders, w.world->ladderCount);
            if (w.actors != nullptr)
            {
                ActorWorld &actors = *w.actors;
                if (age >= kStateV6)
                    skipNewer(a.skips, actors);
#if HLDS_WITH(OPFOR)
                // (The gene worm's clouds' places: not kept, so its saves
                // are laid out as the other games'.)
                a.skips.add(&actors.shots[kShotsKept], sizeof(Projectile) * kCloudShots);
#endif
                stateField(a, actors);
                for (int i = 0; i < actors.count; ++i)
                {
                    if (!carried)
                        a.skips.add(&actors.states[i].quickClip, sizeof(actors.states[i].quickClip));
                    stateField(a, actors.states[i]);
                    if (!carried)
                        --a.skips.count;
                }
                stateArray(a, actors.linkShut, actors.linkCount);
            }
            stateField(a, player);
#if HLDS_WITH(OPFOR)
            // (Where its ropes swing, and how the player on one holds it:
            // Opposing Force's family's, HlOpforWire.hpp. Kept since the
            // doors' places are; in a state from before, its ropes hang
            // afresh.)
            if (expansionHooks.wireArrays != nullptr && age < kStateBeforePlaces)
            {
                fx(*points)[3] = nullptr;
                fx(*before)[3] = nullptr;
                int count = 0;
                expansionHooks.wireArrays(w, points, before, count);
                stateArray(a, points, count);
                stateArray(a, before, count);
                stateField(a, player.rope.value);
            }
#endif
        }

        inline constexpr char kStateMagic[4] = {'H', 'L', 'M', 'S'};
        struct StateHeading
        {
            char magic[4];
            std::uint32_t print;    ///< of the layout of all that is written
            std::uint32_t level;    ///< the cooked map's checksum
            std::uint32_t bytes;    ///< of what follows
            std::int32_t records, brushes, actors, links, corners, ladders;
        };
        static_assert(sizeof(StateHeading) == 40);

        inline void afterMapLay(LogicWorld &w); // (below)
        inline void afterLay(LogicWorld &w, const StateHeading &have, std::uint32_t level, bool *same);

        inline StateHeading stateHeading(LogicWorld &w, PlayerState &player, std::uint32_t level,
                                         int age = kStateNow)
        {
            StateMeasure measure;
            mapState(measure, w, player, age);
            StateHeading h{};
            std::memcpy(h.magic, kStateMagic, sizeof(h.magic));
            h.print = measure.print;
            h.level = level;
            h.bytes = measure.bytes;
            h.records = w.recordCount;
            h.brushes = w.brushCount;
            h.actors = w.actors != nullptr ? w.actors->count : 0;
            h.links = w.actors != nullptr ? w.actors->linkCount : 0;
            h.corners = w.cornerCount;
            h.ladders = w.world != nullptr ? w.world->ladderCount : 0;
            return h;
        }

        /// How many spare places fewer a state of this map has if it was
        /// written before save version 12, when kOldVisitors could come
        /// along and not kMaxVisitors; 0 if the map's spare places are not
        /// those (none, or a match's players').
        inline int spareFewer(const LogicWorld &w)
        {
            return kReadsFourVisitors && w.actors != nullptr && w.actors->count - w.actors->recordCount == kMaxVisitors
                       ? kMaxVisitors - kOldVisitors
                       : 0;
        }

        /// While it lives, the map has `fewer` actors less: what a state
        /// written then is measured and read against. (Reading one sets
        /// the count it was written with; this gives the rest back, which
        /// the map begun afresh has as it begins them.)
        struct FewerActors
        {
            ActorWorld *actors;
            int fewer;
            FewerActors(LogicWorld &w, int less) : actors(w.actors), fewer(less)
            {
                if (actors != nullptr)
                    actors->count -= fewer;
            }
            ~FewerActors()
            {
                if (actors != nullptr)
                    actors->count += fewer;
            }
            FewerActors(const FewerActors &) = delete;
            FewerActors &operator=(const FewerActors &) = delete;
        };

        /// Of a format mapStateFormatOf gives: how old its layout is, and
        /// how many places fewer.
        inline int formatAge(int format) { return (format - 1) % kStateAges; }
        inline int formatFewer(const LogicWorld &w, int format) { return format > kStateAges ? spareFewer(w) : 0; }
    } // namespace detail

    /// The state of the map `w` is of, as it is now. `level`: the cooked
    /// map's own checksum (LevelHeader::crc32).
    /// `age`: laid out as an older build wrote it (detail::kStateV6 and
    /// the like), without the fields added since (for the tests of reading
    /// one).
    inline std::vector<std::uint8_t> takeMapState(LogicWorld &w, PlayerState &player, std::uint32_t level,
                                                  int age = detail::kStateNow)
    {
        const detail::StateHeading heading = detail::stateHeading(w, player, level, age);
        std::vector<std::uint8_t> bytes(sizeof(heading) + heading.bytes);
        std::memcpy(bytes.data(), &heading, sizeof(heading));
        detail::StreamOut out = detail::memoryOut(bytes.data() + sizeof(heading), heading.bytes);
        detail::mapState(out, w, player, age);
        return bytes;
    }

    /// Whether a state with heading `have` is of the map cooked as `level`
    /// itself, and not of that map as it was converted before.
    inline bool mapStateSame(const detail::StateHeading &have, std::uint32_t level) { return have.level == level; }

    /// Which way a state with heading `have` can be laid over the map `w`
    /// is of, whichever conversion of it (a console sent the game: this one
    /// alone, the host's): 1 as this build writes it, 2 as save
    /// version 12 did, 3 as before the doors' places were kept, 4 as save
    /// version 6 did (detail::kState*); 5 to 8 as those, with the fewer spare
    /// places of before version 12 (detail::spareFewer); 0 not at all.
    inline int mapStateFormatOf(const detail::StateHeading &have, LogicWorld &w, PlayerState &player,
                                std::uint32_t level)
    {
#ifndef HLDS_CHILD
        level = have.level;
#endif
        const int fewer = detail::spareFewer(w);
        for (int less = 0; less < 2 && (less == 0 || fewer != 0); ++less)
        {
            const detail::FewerActors scope(w, less != 0 ? fewer : 0);
            for (int age = 0; age < detail::kStateAges; ++age)
            {
                const detail::StateHeading want = detail::stateHeading(w, player, level, age);
                if (std::memcmp(&have, &want, sizeof(have)) == 0)
                    return 1 + age + detail::kStateAges * less;
            }
        }
        return 0;
    }

    /// ... of `bytes`, which must be the whole of it.
    inline int mapStateFormat(const std::uint8_t *bytes, std::size_t size, LogicWorld &w, PlayerState &player,
                              std::uint32_t level)
    {
        detail::StateHeading have;
        if (size < sizeof(have))
            return 0;
        std::memcpy(&have, bytes, sizeof(have));
        if (size != sizeof(have) + have.bytes)
            return 0;
        return mapStateFormatOf(have, w, player, level);
    }

    /// Whether `bytes` is a state that can be laid over the map `w` is of.
    inline bool mapStateFits(const std::uint8_t *bytes, std::size_t size, LogicWorld &w, PlayerState &player,
                             std::uint32_t level)
    {
        return mapStateFormat(bytes, size, w, player, level) != 0;
    }

    /// How long the map state at the head of `bytes` says it is, heading
    /// and all; 0 if that is not one, or is not all there.
    inline std::size_t mapStateLength(const std::uint8_t *bytes, std::size_t size)
    {
        detail::StateHeading have;
        if (size < sizeof(have))
            return 0;
        std::memcpy(&have, bytes, sizeof(have));
        if (std::memcmp(have.magic, detail::kStateMagic, sizeof(have.magic)) != 0 || have.bytes > size - sizeof(have))
            return 0;
        return sizeof(have) + have.bytes;
    }

    /// The state laid over the map, which has just been begun afresh. False
    /// (and nothing touched) if it does not fit. Afterwards every actor's
    /// box is where the actor is. `same`: whether it was of this conversion
    /// of the map (what the monsters think is of use only then).
    inline bool layMapState(const std::uint8_t *bytes, std::size_t size, LogicWorld &w, PlayerState &player,
                            std::uint32_t level, bool *same = nullptr)
    {
        const int format = mapStateFormat(bytes, size, w, player, level);
        if (format == 0)
            return false;
        detail::StreamIn in = detail::memoryIn(bytes + sizeof(detail::StateHeading), size - sizeof(detail::StateHeading));
        {
            const detail::FewerActors scope(w, detail::formatFewer(w, format));
            detail::mapState(in, w, player, detail::formatAge(format));
        }
        detail::StateHeading have;
        std::memcpy(&have, bytes, sizeof(have));
        detail::afterLay(w, have, level, same);
        return true;
    }

    /// The state of the map, heading first, through `out` (to the card, a
    /// piece at a time): the same bytes as takeMapState's. False if the sink
    /// failed.
    inline bool streamMapState(detail::StreamOut &out, LogicWorld &w, PlayerState &player, std::uint32_t level)
    {
        detail::StateHeading heading = detail::stateHeading(w, player, level);
        out.put(&heading, sizeof(heading));
        detail::mapState(out, w, player);
        return out.ok;
    }

    /// ... and laid back from `in`. False, and nothing touched, if its
    /// heading does not fit the map; false also if `in` ran out part of the
    /// way -- the map is then not as it was, nor as it should be, and is to
    /// be begun afresh. (Whoever wrote it checked it whole first: a card
    /// that fails half way is all that is left.)
    inline bool layMapStateStream(detail::StreamIn &in, LogicWorld &w, PlayerState &player, std::uint32_t level,
                                  bool *same = nullptr)
    {
        detail::StateHeading have;
        in.get(&have, sizeof(have));
        if (!in.ok)
            return false;
        const int format = mapStateFormatOf(have, w, player, level);
        if (format == 0)
            return false;
        {
            const detail::FewerActors scope(w, detail::formatFewer(w, format));
            detail::mapState(in, w, player, detail::formatAge(format));
        }
        if (!in.ok)
            return false;
        detail::afterLay(w, have, level, same);
        return true;
    }

    namespace detail
    {
        /// A state laid over another conversion of its map than it was made
        /// on. What it says of the map's things stands, as they are numbered
        /// alike; but not what points into the rest -- where a brush's
        /// collision begins, a picture, a model, a clip, a name -- which may
        /// be elsewhere now. The map's own again, or let go.
        HL_COLD void settleConverted(LogicWorld &w)
        {
            const Model *models = w.models.value;
            for (int i = 0; i < w.brushCount && models != nullptr && w.movers != nullptr; ++i)
            {
                const Model &model = models[w.brushes[i].model];
                w.movers[i].standing.root = model.clipStanding;
                w.movers[i].crouched.root = model.clipCrouched;
            }
            for (int i = 0; i < w.recordCount; ++i)
            {
                if (w.states[i].target >= w.nameCount)
                    w.states[i].target = 0;
            }
            for (LogicEvent &event : w.events)
            {
                if (event.target >= w.nameCount || event.killTarget >= w.nameCount)
                    event.active = false;
            }
            w.shownCount = 0;
            w.marksDueMs = w.linksDueMs = 0; // (looked at again at once)
            if (w.actors == nullptr)
                return;
            ActorWorld &a = *w.actors;
            if (w.level != nullptr)
                gibModelsFind(a, w.level->modelRefs, static_cast<int>(w.level->modelRefCount));
            for (Projectile &shot : a.shots)
            {
                if (shot.sprite != 0xFFFF && shot.sprite >= w.spriteCount)
                    shot.active = false;
            }
            for (Effect &effect : a.effects)
                effect = Effect();
            for (Gib &gib : a.gibs)
                gib = Gib();
            for (Piece &piece : a.pieces)
                piece = Piece();
            for (Decal &decal : a.decals) // (the map's own come back)
                decal = Decal();
            for (std::int16_t &record : a.decalRecord)
                record = 0;
            for (int i = 0; i < a.count; ++i)
            {
                ActorState &s = a.states[i];
                const ActorRecord *record = i < a.recordCount ? &a.records[i] : nullptr;
                if (s.model >= a.modelCount)
                {
                    if (record == nullptr)
                        s.active = false;
                    s.model = record != nullptr ? record->model : 0;
                }
                if (s.name >= w.nameCount)
                    s.name = record != nullptr ? record->name : 0;
                if (s.fires >= w.nameCount)
                    s.fires = 0;
                if (s.goalNode >= a.nodeCount)
                    s.goalNode = -1;
                if (s.fromNode >= a.nodeCount)
                    s.fromNode = -1;
                const ModelView *model = s.model < a.modelCount ? &a.models[s.model] : nullptr;
                const int clips = model != nullptr && model->header != nullptr ? model->header->clipCount : 0;
                if (s.restClip >= clips)
                    s.restClip = -1;
                if (s.clip >= clips)
                    s.clip = s.restClip;
                if (s.quickClip > clips)
                    s.quickClip = 0;
                if (s.clip >= 0 && (s.frame >> 8) >= static_cast<std::uint32_t>(model->clips[s.clip].frameCount))
                    s.frame = s.lastFrame = 0;
            }
        }

        /// ... and what follows any of them.
        inline void afterLay(LogicWorld &w, const StateHeading &have, std::uint32_t level, bool *same)
        {
            const bool itself = mapStateSame(have, level);
#ifndef HLDS_CHILD
            if (!itself)
                settleConverted(w);
#endif
            if (same != nullptr)
                *same = itself;
            afterMapLay(w);
        }

        /// What follows a map's state laid back: what is worked out from it.
        inline void afterMapLay(LogicWorld &w)
        {
            // A train is turned as its map has it, for good: not as a save made
            // by another build of the converter says (c0a0e's tram door was once
            // cooked turned the wrong way round).
            for (int i = 0; i < w.recordCount; ++i)
            {
                const LogicRecord &record = w.records[i];
                if (record.kind != static_cast<std::uint8_t>(LogicKind::Train) || record.brush == kNoBrush ||
                    record.brush >= w.brushCount)
                    continue;
                const std::uint16_t turned[3] = {static_cast<std::uint16_t>(record.extra[0]),
                                                 static_cast<std::uint16_t>(record.extra[1]),
                                                 static_cast<std::uint16_t>(record.extra[2])};
                const fx at[3] = {w.brushStates[record.brush].pos[0], w.brushStates[record.brush].pos[1],
                                  w.brushStates[record.brush].pos[2]};
                logicPlaceBrushTurned(w, record.brush, at, turned);
            }
            // (What the monsters thought is not kept: they think afresh.)
            if (w.actors != nullptr)
                aiRestart(*w.actors);
            if (w.actors != nullptr && w.actors->boxes != nullptr)
            {
                for (int i = 0; i < w.actors->count; ++i)
                    actorPlaceBox(*w.actors, i);
            }
            // The boxes are met as boxes again, where the save has them: their
            // hulls are not in it (only where in their tables they begin), and
            // a save from before they were boxes has them as brushes.
            detail::boxHullsSet(w);
            for (int i = 0; i < w.recordCount; ++i)
            {
                const LogicRecord &record = w.records[i];
                if (record.kind == static_cast<std::uint8_t>(LogicKind::Pushable) && record.brush != kNoBrush &&
                    record.brush < w.brushCount)
                    logicPlaceBrush(w, record.brush, w.brushStates[record.brush].pos);
            }
            // (The brushes are where the save has them: so is the table of
            // where they are.)
            if (w.world != nullptr)
                moverReachAll(*w.world);
            autoRearm(w);
        }
    } // namespace detail

    /// How long `thing` is when written: for reading it back from where it
    /// was put.
    template <class T>
    std::size_t stateBytes(T &thing)
    {
        detail::StateMeasure measure;
        detail::stateField(measure, thing);
        return measure.bytes;
    }

    /// Anything else that is all fields (what the console keeps beside the
    /// map: the weapon in hand, the lamp, who came along), the same way.
    template <class T>
    void appendState(std::vector<std::uint8_t> &bytes, T &thing)
    {
        const std::size_t at = bytes.size();
        bytes.resize(at + stateBytes(thing));
        detail::StreamOut out = detail::memoryOut(bytes.data() + at, bytes.size() - at);
        detail::stateField(out, thing);
    }
    /// Before what the console keeps beside a map's state in a save (its
    /// weapon, its view, ConsoleKept: from save version 9): what it is, so a
    /// save of another build's can have it passed over and the map still laid.
    inline constexpr char kConsoleMagic[4] = {'H', 'L', 'C', 'N'};
    struct ConsoleHeading
    {
        char magic[4];
        std::uint32_t print; ///< of the layout of what follows
        std::uint32_t bytes;
    };
    static_assert(sizeof(ConsoleHeading) == 12);
    template <class... T>
    ConsoleHeading consoleHeading(T &...things)
    {
        detail::StateMeasure measure;
        (detail::stateField(measure, things), ...);
        ConsoleHeading h{};
        std::memcpy(h.magic, kConsoleMagic, sizeof(h.magic));
        h.print = measure.print;
        h.bytes = measure.bytes;
        return h;
    }

    template <class T>
    bool readState(const std::uint8_t *bytes, std::size_t size, std::size_t &at, T &thing)
    {
        const std::size_t length = stateBytes(thing);
        if (at + length > size)
            return false;
        detail::StreamIn in = detail::memoryIn(bytes + at, length);
        detail::stateField(in, thing);
        at += length;
        return true;
    }

    /// The Arrival at the head of a save's state: its own fields, then what
    /// it carries of the player (from save version 13).
    inline void appendArrival(std::vector<std::uint8_t> &bytes, Arrival &arrival)
    {
        appendState(bytes, arrival);
        appendState(bytes, arrival.carried.value);
    }

#if HLDS_WITH(DECAY)
    /// The crc32 of the map's own state in a save's (`state`, as this build
    /// makes it): what takeMapState's bytes come to, without taking it again.
    /// 0 if there is none.
    inline std::uint32_t savedMapCrc(const std::vector<std::uint8_t> &state)
    {
        std::vector<std::uint8_t> before;
        Arrival none{};
        appendArrival(before, none);
        detail::StateHeading heading;
        if (state.size() < before.size() + sizeof(heading))
            return 0;
        std::memcpy(&heading, state.data() + before.size(), sizeof(heading));
        const std::size_t bytes = sizeof(heading) + heading.bytes;
        if (state.size() - before.size() < bytes)
            return 0;
        return crc32(state.data() + before.size(), static_cast<std::uint32_t>(bytes));
    }
#endif

    /// ... read back, of save `version`: with room for four who came along
    /// before version 12, and carrying nothing of the player before 13.
    [[gnu::noinline]] inline bool readArrival(const std::uint8_t *bytes, std::size_t size, std::size_t &at,
                                              std::uint16_t version, Arrival &out)
    {
        out.carried.value = ArrivalCarry();
        if (version >= 13)
            return readState(bytes, size, at, out) && readState(bytes, size, at, out.carried.value);
        if (version >= 12)
            return readState(bytes, size, at, out);
        if (!kReadsFourVisitors)
            return false;
        ArrivalOld old;
        if (!readState(bytes, size, at, old))
            return false;
        out = arrivalOf(old);
        return true;
    }
} // namespace hldata

#include "HlAiSave.hpp"

namespace hldata
{
    /// What of a map that is left is kept for when it is come back to
    /// (SaveMapState): what is broken -- and, on the same bits, what is used
    /// up: a trigger that fires once, a maker that has made all it makes, a
    /// scene played (a save from before has only the broken; a build from
    /// before reads only those); and who is gone, picked up or killed, the
    /// people too. (Not the places a monstermaker keeps: those start empty
    /// anyway, and a spent maker makes nobody again.)
    inline void mapRemember(SaveMapState &slot, const LogicWorld &logic, const ActorWorld &actors)
    {
        slot.broken.assign((logic.recordCount + 7) / 8, 0);
        for (int i = 0; i < logic.recordCount; ++i)
        {
            if (logic.states[i].dead &&
                (detail::isBreakable(logic.records[i]) || detail::staysSpent(logic.records[i])))
                slot.broken[i >> 3] |= static_cast<std::uint8_t>(1u << (i & 7));
        }
        slot.gone.assign((actors.recordCount + 7) / 8, 0);
        for (int i = 0; i < actors.recordCount; ++i)
        {
            const ActorState &actor = actors.states[i];
            if (actors.records[i].flags & kActorDormant)
                continue;
            if (!actor.active || ((fights(actor.kind) || isPerson(actor.kind)) && actor.ai >= kAiDying))
                slot.gone[i >> 3] |= static_cast<std::uint8_t>(1u << (i & 7));
        }
    }

    /// ... and laid over the map as it starts, come back to.
    inline void mapRestore(const SaveMapState &map, LogicWorld &logic, ActorWorld &actors)
    {
        for (int i = 0; i < logic.recordCount && (i >> 3) < static_cast<int>(map.broken.size()); ++i)
        {
            if (!(map.broken[i >> 3] & (1u << (i & 7))))
                continue;
            if (detail::staysSpent(logic.records[i]))
            {
                // Used up: it does not happen again.
                logic.states[i].dead = true;
                logic.states[i].running = false;
                continue;
            }
            // Only what breaks, whatever the file says: a bit against
            // anything else is ignored.
            if (!detail::isBreakable(logic.records[i]))
                continue;
            logic.states[i].dead = true;
            if (logic.records[i].brush != kNoBrush)
                logicSetBrushActive(logic, logic.records[i].brush, false);
        }
        // (The map is begun afresh: its multisources are off, and what fired
        // into one fires again.)
        detail::autoRearm(logic);
        for (int i = 0; i < actors.recordCount && (i >> 3) < static_cast<int>(map.gone.size()); ++i)
        {
            // Only what can be killed or picked up, whatever the file says.
            const std::uint8_t kind = actors.records[i].kind;
            if (!(map.gone[i >> 3] & (1u << (i & 7))) ||
                !(fights(kind) || isPerson(kind) || kind == static_cast<std::uint8_t>(ActorKind::Item)))
                continue;
            actors.states[i].active = false;
            actorPlaceBox(actors, i);
        }
    }
} // namespace hldata
