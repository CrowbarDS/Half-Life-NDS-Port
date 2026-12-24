#pragma once

// Playing alone, and looking for others online (SEARCH FOR PLAYERS): which
// of those the relay says are there (HlRelay.hpp's Around) the player is
// told of, and when.
//
// The relay says who is there, not what is new: an answer lost on the way
// loses nothing, and what is new is worked out here. Each one is told of
// once as they come ("GORDON is online"), and once as they open a match; one
// person not twice in kSeekSame, and nobody within kSeekSpace of the last.
// One not seen for as long as kSeekSame is forgotten, and new again.
//
// Times are in sixtieths of a second (the console's vblanks). No heap, no
// console: the relay's tests run it.

#include <cstdint>
#include <cstring>

#include "HlRelay.hpp"

namespace hldata
{
    inline constexpr std::uint32_t kSeekSpace = 30 * 60;
    inline constexpr std::uint32_t kSeekSame = 5 * 60 * 60;
    /// One the relay last said was there this long ago may be gone.
    inline constexpr std::uint32_t kSeekFresh = kRelaySeekGoneMs * 60 / 1000;

    class SeekNews
    {
    public:
        static constexpr int kPeople = 24;

        /// An `Around` at `now`: who is there. (`mine`: the player's own
        /// name, which is no news -- this console as it was before it was
        /// started again.)
        void heard(const RelayPerson *people, int count, const char *mine, std::uint32_t now)
        {
            for (int i = 0; i < count; ++i)
            {
                char name[kNetTextBytes];
                clean(people[i].name, name);
                if (name[0] == 0 || std::strncmp(name, mine, kNetTextBytes) == 0)
                    continue;
                Person *one = find(name, now);
                if (one == nullptr)
                    continue;
                one->match = people[i].match;
                // (Their match closed: another one is news again.)
                one->toldMatch = one->toldMatch && one->match;
                one->seenAt = now;
            }
        }

        /// Who is to be told of at `now`, if anyone: their name (into
        /// `name`, kNetTextBytes) and whether they opened a match. Told
        /// then: it is not given twice.
        bool take(std::uint32_t now, char *name, bool &match)
        {
            if (spoke_ && now - spokeAt_ < kSeekSpace)
                return false;
            // (One who opened a match first: there is something to join.)
            Person *best = nullptr;
            for (Person &one : people_)
            {
                if (!one.used || now - one.seenAt >= kSeekFresh)
                    continue;
                if (one.told && (one.toldMatch || !one.match || now - one.toldAt < kSeekSame))
                    continue;
                if (best == nullptr || (one.match && !best->match))
                    best = &one;
            }
            if (best == nullptr)
                return false;
            best->told = true;
            best->toldMatch = best->match;
            best->toldAt = spokeAt_ = now;
            spoke_ = true;
            std::memcpy(name, best->name, kNetTextBytes);
            match = best->match;
            return true;
        }

    private:
        struct Person
        {
            char name[kNetTextBytes];
            bool used, match;
            bool told, toldMatch; ///< told of, and (then) as one with a match
            std::uint32_t seenAt, toldAt;
        };

        /// A name as it can be shown: a stranger's, it may hold anything.
        static void clean(const char *from, char *to)
        {
            std::memset(to, 0, kNetTextBytes);
            bool any = false;
            for (int i = 0; i < kNetTextBytes - 1 && from[i] != 0; ++i)
            {
                const unsigned char c = static_cast<unsigned char>(from[i]);
                to[i] = c < 32 || c == 127 ? ' ' : from[i];
                any = any || to[i] != ' ';
            }
            if (!any)
                to[0] = 0;
        }

        /// `name`'s place: its own, a free one, or that of one long gone.
        /// None: too many are there, and this one is not told of yet.
        Person *find(const char *name, std::uint32_t now)
        {
            Person *free = nullptr;
            for (Person &one : people_)
            {
                if (one.used && now - one.seenAt >= kSeekSame)
                    one.used = false;
                if (!one.used)
                    free = free == nullptr ? &one : free;
                else if (std::memcmp(one.name, name, kNetTextBytes) == 0)
                    return &one;
            }
            if (free == nullptr)
                return nullptr;
            *free = Person{};
            std::memcpy(free->name, name, kNetTextBytes);
            free->used = true;
            return free;
        }

        Person people_[kPeople] = {};
        bool spoke_ = false;
        std::uint32_t spokeAt_ = 0;
    };
} // namespace hldata
