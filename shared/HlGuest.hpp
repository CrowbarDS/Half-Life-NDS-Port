#pragma once

// What a console with no card is sent (the Download Play child): a GUEST
// STREAM, made by the converter (air/ on the host's card) and read as it
// arrives. Each member goes straight to where it is to stay -- the level's
// block, a model's, a sound clip, video memory -- and nothing of the stream
// is kept: there is no archive in a guest's memory.
//
// Three kinds of stream:
//  - the common one, once, at the start: the letters, the display's pictures,
//    the menu's sounds;
//  - a group's base (the maps of a game between consoles, the Hazard Course,
//    Uplink), once: the models and sounds every map of the group has, which
//    stay from one map to the next;
//  - a map's own: its level, its textures and sprites, the skins of all its
//    models (video memory is laid out again with every map), and the models
//    and sounds the base has not.
//
// A stream is a header, then its members in the order the console loads
// them: the level, textures, sprites, models, skins, sounds. A member is a
// record and its bytes: LZ77 (HlLz77Stream.hpp) or as they are.

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "HlDsCut.hpp"
#include "HlDsiGx.hpp"
#include "HlWaterGx.hpp"
#include "HlLz77Stream.hpp"

namespace hldata
{
    inline constexpr char kGuestMagic[4] = {'H', 'L', 'G', 'S'};
    inline constexpr std::uint16_t kGuestVersion = 1;

    enum class GuestKind : std::uint8_t
    {
        Level,   ///< "level.N": a piece of the level, at its place in the block
        Texture, ///< "tex/...": into video memory
        Sprite,  ///< "spr/...": into video memory
        Model,   ///< "mdl/<name>.hmd": the model's block
        Skin,    ///< "mdl/<skin>.htx": into video memory (a held weapon's: kept in RAM)
        Sound,   ///< "snd/<name>.hsn": a clip
        Ui,      ///< "ui/...": the display's pictures and letters
        Count
    };

    inline constexpr std::uint8_t kGuestLz77 = 1; ///< the member's bytes are LZ77
    /// Kept as it came, packed, and undone only when it is opened: a weapon
    /// the map has lying about (its model and skin, "wpn/..."), one of which
    /// is in memory whole at a time -- when it is in hand -- as on a card.
    inline constexpr std::uint8_t kGuestKeepPacked = 2;

    struct GuestHeader
    {
        char magic[4];
        std::uint16_t version;
        std::uint16_t levelVersion; ///< the level format, as the manifest's
        std::uint32_t members;
        std::uint32_t rawBytes;     ///< what the members come to, undone
        std::uint32_t streamBytes;  ///< the whole stream, header and all
    };
    static_assert(sizeof(GuestHeader) == 20);

    struct GuestMember
    {
        std::uint8_t kind;  ///< GuestKind
        std::uint8_t flags; ///< kGuest*
        std::uint16_t nameBytes;
        std::uint32_t rawSize;
        std::uint32_t packedSize; ///< what follows the name
    };
    static_assert(sizeof(GuestMember) == 12);

    inline constexpr std::uint16_t kGuestNameMost = 63;

    // What a guest has of a DS's memory, and what of it a map may take: the
    // converter's account of each map (Converter.cpp, packAirGroups), checked
    // against the child itself on 29 Oct 2026 (melonDS, DS mode; the readout's
    // "heap L M S B" row, a map's streams read off the card as the air would
    // bring them).
    //
    // The program: its code and data (child/out/hl-child.nds's __end__,
    // 0x02165B6C; tools/child_size.py says if it has grown past this). Raised
    // with eight players, their profiles and sprays (0x0216E19C, 30 Oct 2026):
    // the map nearest the limit, doublecross, was 128 KB under it; and again
    // with the host's and the lobby's pages (0x0217154C): about 96 KB under.
    // Lowered when the child stopped carrying the saves (0x02168D24, 30 Oct
    // 2026: phase 6's second round). Raised 2 KB for the long jump, pulled
    // and floating boxes and the tanks' sprites (3 Nov 2026): subtransit,
    // the map nearest the limit, is then 3 KB under it. Raised 1 KB for
    // wheels turned while USE is held (8 Nov 2026): subtransit was over by
    // then already; crossfire, the nearest that fits, is about 32 KB under.
    // Raised 2 KB for a demo's map sent whole, its music with it (8 Nov
    // 2026): crossfire about 30 KB under. Raised 6 KB for the egon's beam as
    // the game draws it, and the others' beams in a match (8 Nov 2026).
    // Raised 1 KB for a box shoving another on (8 Nov 2026): no map drops.
    // Raised 1 KB for ladders that lean or are turned (8 Nov 2026): none.
    // Raised 1 KB for brushes whose collision reaches past their box
    // (10 Nov 2026: c1a0d's suit case). Raised 1 KB for soldiers who
    // shoot from their ropes (12 Nov 2026): no map drops. Raised 2 KB for
    // the hazard course's rats (12 Nov 2026): none. Raised 2 KB for a roach
    // that runs from a light and monsters that shoot from their posed
    // arms (12 Nov 2026): none; t0a0b1 the nearest, about 23 KB under.
    // Raised 1 KB for the apache's gun and the turrets' muzzles, posed as
    // they are drawn (12 Nov 2026): none; t0a0b1 about 22 KB under.
    // Raised 1 KB for a scripted walker put on its mark only out of sight,
    // and the bones' unit table (13 Nov 2026): none; t0a0b1 about 21 KB under.
    // Raised 1 KB for track changes that go up and down for anyone who uses
    // them (14 Nov 2026): none; t0a0b1 about 20 KB under.
    // Raised 2 KB for BlocksDS's own growth (its allocator now has the fast
    // memories' heaps; 16 Nov 2026): none; t0a0b1 about 18 KB under.
    // Raised 1 KB for leeches that keep still out of sight and lasers that
    // strike ten times a second (16 Nov 2026): none; t0a0b1 about 17 KB under.
    // Raised 1 KB for the families' tables (the bosses and the soldiers set
    // up as they come, 16 Nov 2026) -- until the child goes without them:
    // none; t0a0b1 about 16 KB under. Lowered 92 KB when it did (0x021646C8,
    // 16 Nov 2026): the bosses and the soldiers are libraries apart, which
    // the host sends a demo's console as one of its maps needs them, and no
    // map of a match has (source/game/Families.cpp). A match's guest's peak
    // has nothing of them.
    // Raised 8 KB at once, to 9 KB over 0x1646C8, with the child at its
    // allowance: room for that day's changes (code out of ITCM, the heap's
    // fixes) and what comes next, instead of a kilobyte a fix. t0a0b1 is
    // to stay at least 64 KB under (17 Nov 2026): none; t0a0b1 about 102 KB
    // under.
    // Raised 2 KB, to 11 KB over 0x1646C8, with the child 112 bytes over
    // after cut-scene cameras that look at a monster's feet (26 Nov 2026).
    // Raised 2 KB, to 13 KB over 0x1646C8, with the child 816 bytes over
    // after ITCM round three (the long branches to what moved into ITCM;
    // 26 Nov 2026).
    // Raised 6 KB, to 19 KB over 0x1646C8, with the child 5,392 bytes over
    // after the lamp's grid kept the sides' crossings of its lines (no more
    // cracks where a side lies along one; 26 Nov 2026): t0a0b1 about 72 KB
    // under.
    // Raised 128 bytes, with the child 112 over after a model's body parts
    // were chosen without their divides (most of the 32-bit divides of a
    // DS frame with soldiers in view; 26 Nov 2026).
    // Raised 512 bytes, with the child 400 over after the monsters' ways
    // went through doors a button opens and through crates, as the game's
    // routing tables do (28 Nov 2026).
    // Raised 1,408 bytes, with the child 976 over after a third voice for
    // speech, so that a panel's line said beside someone talking does not
    // cut them off (28 Nov 2026): no map drops by the cook's own figures.
    // Raised 512 bytes, with the child 368 over after people falling onto a
    // slope slide down it, as the game's step physics has them (28 Nov
    // 2026): no map drops by the cook's own figures.
    // Raised 2,048 bytes, with the child 1,904 over after scripted monsters
    // settle on their marks by the game's tasks and its gargantua's flame
    // and eyes were made the game's (28 Nov 2026): no map drops by the
    // cook's own figures (the tightest, t0a0b1, has 76 KB to spare).
    // Raised 512 bytes, with the child 352 over after a door with a name
    // says it is locked when run into (the game's DoorTouch: the Hazard
    // Course's doors, sent to guests, have it) and locked doors and buttons
    // keep the game's waits (28 Nov 2026): no map drops by the cook's own
    // figures (t0a0b1 has 75 KB to spare).
    // Raised 512 bytes, with the child 128 over after a script that played
    // no clip leaves its actor where it put them, as the game's CineCleanup
    // (the Hazard Course's scripts, sent to guests, use it) (28 Nov 2026):
    // no map drops by the cook's own figures (t0a0b1 has 75 KB to spare).
    // Raised 1,024 bytes, with the child 928 over after a soda machine
    // gives the game's cans, taken from the tray for their health (the
    // Hazard Course's machines, and disposal's and hldemo2's, are sent to
    // guests) (28 Nov 2026): no map drops by the cook's own figures
    // (t0a0b1 has 74 KB to spare).
    // Raised 2,560 bytes, with the child 2,380 over after what is only
    // there to look better gives way before the world's far end is cut
    // (HlYield.hpp: the lamp, the marks and the pieces, nearest first)
    // (28 Nov 2026): no map drops by the cook's last figures (t0a0b1 had
    // 74 KB to spare).
    // Raised 512 bytes, with the child 268 over after every cut is fogged,
    // whatever the fog setting (28 Nov 2026): no map drops by the cook's
    // last figures (t0a0b1 had 74 KB to spare).
    // Raised 2,560 bytes, with the child 2,156 over after the marks follow
    // the game's rules (TraceBleed's lines, the MP5's tracers, each map's
    // own sheet) (28 Nov 2026): no map drops by the cook's last figures
    // (t0a0b1 had 74 KB to spare).
    // Raised 2,048 bytes, with the child 1,676 over after each mark lies
    // along its wall's texture (MarkAxis.cpp) (28 Nov 2026): no map drops
    // by the cook's last figures (t0a0b1 had 74 KB to spare).
    // Raised 512 bytes, with the child 300 over after each console lists the
    // vote's maps in an order of its own (HlNetVote.hpp's NetVoteOrder;
    // 29 Nov 2026): no map drops by the cook's last figures (t0a0b1 had
    // 74 KB to spare).
    // Raised 512 bytes, with the child 108 over after the player's Favour and
    // Decals/debris (29 Nov 2026): no map drops by the cook's last figures
    // (t0a0b1 had 74 KB to spare).
    // Raised 1,024 bytes, with the child 100 over after Opposing Force's
    // weapons (their ids, save v10; their table rows are left out of the
    // child) (30 Nov 2026): the cook's last figures had t0a0b1 74 KB to
    // spare, before the raises since; not re-cooked.
    // Raised 512 bytes, with the child 336 over after a body stops a round
    // and takes its damage, as the game's (8 Dec 2026): no map drops by the
    // cook's last figures (t0a0b1 had 74 KB to spare, before the raises
    // since; not re-cooked).
    // Raised 2,560 bytes, with the child 2,384 over after a save keeps what
    // the monsters have asked of the think worker (8 Dec 2026): as above.
    // Raised 2,048 bytes, with the child 1,568 over after a door or a button
    // says its lines in the game's order, kept in a save (8 Dec 2026): as
    // above.
    // Raised 512 bytes, with the child 64 over after the lamp lights the
    // world's and the brushes' surfaces in one order and leaves a wall seen
    // edge-on dark (9 Dec 2026): as above.
    // Raised 512 bytes, with the child 72 over after the game's memcpy,
    // memset and memmove are back (HwCopy.s), on a libnds whose system
    // counter runs from the start (11 Dec 2026): as above.
    // Raised 3,584 bytes, with the child 3,224 over after Model and World
    // detail full, draw distance auto, and what lay on a broken crate
    // falling (15 Dec 2026): as above.
    // Raised 2,048 bytes, with the child 1,784 over after thrown things and
    // gibs lie on lifts, boxes and turned brushes and ride them (15 Dec
    // 2026): as above.
    // Raised 512 bytes, with the child 116 over after a model may carry
    // chrome, which a guest's reads past (16 Dec 2026): as above.
    // Raised 512 bytes, with the child 52 over after libnds's locks for the
    // C library's files are made right (17 Dec 2026): as above.
    // Raised 512 bytes, with the child 168 over after the brush entities
    // take all of the spare off the screen and unfinished lines step what
    // gives way (17 Dec 2026): as above.
    // Raised 4,608 bytes, with the child 4,244 over after a DSi sent the
    // game does all the game's rules (HlFullGuest.hpp: the calls a DS
    // guest passes by, and the inlining they move) (18 Dec 2026): as above.
    // Raised 512 bytes, with the child 460 over after the player is held as
    // the game holds them (a camera that takes the controls, a
    // trigger_playerfreeze) (21 Dec 2026): t0a0b1, the nearest that fits,
    // keeps 46 KB.
    // Raised 512 bytes, with the child 428 over after a skin is laid out
    // for its map's heads (a head it has not drawn as one it has, 21 Dec
    // 2026): t0a0b1, the nearest that fits, keeps 24 KB.
    // Raised 512 bytes, with the child 124 over after a round goes through
    // the holes of a brush, not only past its box (23 Dec 2026): as above.
    inline constexpr std::uint32_t kGuestImageBytes = 0x1646C8 + 40 * 1024 + 14336;
    /// The heap's end: the end of main RAM less what the start-up code keeps
    /// (48 KB) -- a DS's, and a DSi's in DSi mode (Opposing Force's guests
    /// are no other).
    inline constexpr std::uint32_t kGuestRamBytes = 0x3F4000;
    inline constexpr std::uint32_t kGuestRamBytesDsi = 0xFF4000;
    /// What the engine holds beside a map's data -- its tables, the world's
    /// drawing lists, the game's state, the weapons' skins kept in memory:
    /// measured 231 KB (frenzy) and 274 KB (datacore); and the common
    /// stream's files kept all along (AirDevice's keptCommon: the title's
    /// background and the logos -- 41 KB -- and the suit for the lobby, 45).
    inline constexpr std::uint32_t kGuestReserveBytes = (288 + 41 + 45) * 1024;
    /// What must still be free once the map is in, for what is made while it
    /// is played.
    inline constexpr std::uint32_t kGuestPlayBytes = 128 * 1024;

    /// A map's peak in a guest's memory: the program, the engine's reserve,
    /// and what the map's data comes to there -- its level, its models and
    /// sounds, and the group's base (models and sounds). Textures are in
    /// video memory and not counted.
    inline constexpr std::uint32_t guestPeak(std::uint32_t mapData)
    {
        return kGuestImageBytes + kGuestReserveBytes + mapData;
    }
    inline constexpr bool guestFits(std::uint32_t mapData, bool dsi = false)
    {
        return guestPeak(mapData) + kGuestPlayBytes <= (dsi ? kGuestRamBytesDsi : kGuestRamBytes);
    }

    /// Where a guest stream's bytes come from: the air, or (a test) a file
    /// in memory. Gives the next bytes there are, waiting for some if it
    /// must; false when there are no more (the stream ended, or was lost).
    struct GuestSupply
    {
        virtual ~GuestSupply() = default;
        virtual bool more(const std::uint8_t *&data, std::size_t &size) = 0;
    };

    /// A guest stream, read in order as it comes: member by member, each
    /// one's bytes undone straight into whatever the reader gives them to,
    /// in pieces of any size. Nothing of the stream is kept but the piece of
    /// it being read and the LZ77 window (HlLz77Stream.hpp).
    class GuestCursor
    {
    public:
        explicit GuestCursor(GuestSupply &supply) : supply_(supply) {}

        /// The stream's header. False if it is not a guest stream of this
        /// version.
        bool start()
        {
            failed_ = !take(&header_, sizeof(header_)) || std::memcmp(header_.magic, kGuestMagic, 4) != 0 ||
                      header_.version != kGuestVersion;
            return !failed_;
        }

        /// On to the next member (what is left of this one passed over).
        /// False at the end, or if the stream is wrong.
        bool next()
        {
            if (failed_ || !skip() || membersRead_ == header_.members)
                return false;
            if (!take(&member_, sizeof(member_)) || member_.kind >= static_cast<std::uint8_t>(GuestKind::Count) ||
                member_.nameBytes == 0 || member_.nameBytes > kGuestNameMost ||
                (!(member_.flags & kGuestLz77) && member_.packedSize != member_.rawSize) ||
                !take(name_, member_.nameBytes))
            {
                failed_ = true;
                return false;
            }
            name_[member_.nameBytes] = '\0';
            ++membersRead_;
            packedLeft_ = member_.packedSize;
            taken_ = 0;
            open_ = true;
            if (member_.flags & kGuestLz77)
                lz_.begin(member_.rawSize);
            return true;
        }

        const GuestMember &member() const { return member_; }
        const char *name() const { return name_; }
        /// Of the member: its bytes undone so far.
        std::uint32_t taken() const { return taken_; }

        /// Up to `want` of the member's bytes, undone, into `out`. What was
        /// given: less than asked only at the member's end, or if the stream
        /// is wrong.
        std::size_t read(std::uint8_t *out, std::size_t want)
        {
            std::size_t got = 0;
            while (open_ && !failed_ && got < want && taken_ < member_.rawSize)
            {
                if (inLeft_ == 0 && !supply_.more(in_, inLeft_))
                {
                    failed_ = true;
                    break;
                }
                std::size_t avail = inLeft_ < packedLeft_ ? inLeft_ : packedLeft_;
                const std::size_t before = avail;
                std::size_t wrote;
                if (member_.flags & kGuestLz77)
                {
                    wrote = lz_.pump(in_, avail, out + got, want - got);
                    if (lz_.failed() || (wrote == 0 && avail == 0 && packedLeft_ == 0))
                        failed_ = true;
                }
                else
                {
                    wrote = want - got < avail ? want - got : avail;
                    std::memcpy(out + got, in_, wrote);
                    in_ += wrote;
                    avail -= wrote;
                }
                const std::size_t used = before - avail;
                inLeft_ -= used;
                packedLeft_ -= static_cast<std::uint32_t>(used);
                got += wrote;
                taken_ += static_cast<std::uint32_t>(wrote);
            }
            return got;
        }

        /// The member's bytes as they came (packed, if they are), all of them,
        /// into `out` (room for packedSize). False if the stream is wrong.
        bool readPacked(std::uint8_t *out)
        {
            if (!open_ || taken_ != 0 || packedLeft_ != member_.packedSize)
                return false;
            const bool got = take(out, member_.packedSize);
            packedLeft_ = 0;
            taken_ = member_.rawSize;
            open_ = false;
            failed_ = failed_ || !got;
            return got;
        }

        /// What is left of the member passed over, unread.
        bool skip()
        {
            if (!open_)
                return !failed_;
            while (packedLeft_ > 0 && !failed_)
            {
                if (inLeft_ == 0 && !supply_.more(in_, inLeft_))
                {
                    failed_ = true;
                    break;
                }
                const std::size_t step = inLeft_ < packedLeft_ ? inLeft_ : packedLeft_;
                in_ += step;
                inLeft_ -= step;
                packedLeft_ -= static_cast<std::uint32_t>(step);
            }
            open_ = false;
            return !failed_;
        }

        bool failed() const { return failed_; }
        /// Every member has been gone past.
        bool ended() const { return !failed_ && membersRead_ == header_.members && !open_; }
        const GuestHeader &header() const { return header_; }

    private:
        bool take(void *to, std::size_t size)
        {
            auto *at = static_cast<std::uint8_t *>(to);
            while (size > 0)
            {
                if (inLeft_ == 0 && !supply_.more(in_, inLeft_))
                    return false;
                const std::size_t step = inLeft_ < size ? inLeft_ : size;
                std::memcpy(at, in_, step);
                at += step;
                in_ += step;
                inLeft_ -= step;
                size -= step;
            }
            return true;
        }

        GuestSupply &supply_;
        GuestHeader header_{};
        GuestMember member_{};
        char name_[kGuestNameMost + 1] = {};
        const std::uint8_t *in_ = nullptr;
        std::size_t inLeft_ = 0;
        std::uint32_t packedLeft_ = 0;
        std::uint32_t taken_ = 0;
        std::uint32_t membersRead_ = 0;
        bool open_ = false;
        bool failed_ = false;
        Lz77Stream lz_;
    };

    /// What a member is, by its name (the converter's and the console's
    /// agree through this).
    inline GuestKind guestKindOf(const char *name)
    {
        auto starts = [&](const char *prefix) { return std::strncmp(name, prefix, std::strlen(prefix)) == 0; };
        const std::size_t length = std::strlen(name);
        // (The water's runs are read with the level, by a DSi alone: of its
        // kind, a console that does not ask for them goes past them.)
        if (starts("level.") || std::strcmp(name, kWaterGxMember) == 0)
            return GuestKind::Level;
        if (starts("tex/"))
            return GuestKind::Texture;
        if (starts("spr/"))
            return GuestKind::Sprite;
        if (starts("mdl/"))
            return length > 4 && std::strcmp(name + length - 4, ".hmd") == 0 ? GuestKind::Model : GuestKind::Skin;
        if (starts("snd/"))
            return GuestKind::Sound;
        return GuestKind::Ui;
    }

    /// What a map's archive holds for a console with the card that a console
    /// sent the game never reads: a DS's cut of a level too big for it and
    /// its sections (HlDsCut.hpp), a DSi's finer runs (HlDsiGx.hpp), a
    /// model's keys kept apart (HlModel.hpp's .hmk). Never sent to one: in
    /// its stream, read in the loaders' order, one would stand in the way of
    /// all that comes after it -- never asked for, and of a kind no loader's
    /// question goes past.
    inline bool guestNeverReads(const char *name)
    {
        const std::size_t length = std::strlen(name);
        return std::strcmp(name, kDsCutMember) == 0 || std::strcmp(name, kDsVisMember) == 0 ||
               std::strcmp(name, kDsGxMember) == 0 || std::strcmp(name, kDsiGxMember) == 0 ||
               (length > 4 && std::strcmp(name + length - 4, ".hmk") == 0);
    }
} // namespace hldata
