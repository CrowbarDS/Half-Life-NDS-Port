#include "hlds/Ps2Disc.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <system_error>
#include <thread>

#include "hlds/Converter.hpp"
#include "hlds/EntityParser.hpp"
#include "hlds/Inflate.hpp"
#include "hlds/Ps2Map.hpp"
#include "hlds/Ps2Model.hpp"
#include "hlds/Ps2Picture.hpp"
#include "hlds/WorkPlan.hpp"

namespace fs = std::filesystem;

namespace hlds
{
    namespace
    {
        /// Raised when what is made of a disc changes: a copy made before is
        /// made again, and its maps are known to be others.
        constexpr int kCopyVersion = 2;
        constexpr const char *kMark = "ps2disc.txt";

        using Bytes = std::vector<std::uint8_t>;

        std::uint32_t le32(const std::uint8_t *p)
        {
            return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8 |
                   static_cast<std::uint32_t>(p[2]) << 16 | static_cast<std::uint32_t>(p[3]) << 24;
        }

        std::string lowered(std::string text)
        {
            for (char &c : text)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return text;
        }

        bool endsWith(const std::string &text, const char *end)
        {
            const std::size_t n = std::strlen(end);
            return text.size() >= n && text.compare(text.size() - n, n, end) == 0;
        }

        /// A pak of the disc's: its table, and its bytes if it was packed whole.
        struct Pak
        {
            struct Entry
            {
                std::string name; ///< in small letters
                std::uint32_t at = 0, size = 0;
            };
            std::string file;
            Bytes whole;
            std::vector<Entry> entries;

            bool open(const Ps2Source &disc, const std::string &name, std::string &why)
            {
                file = name;
                std::uint64_t size = 0;
                const auto wrong = [&](const char *what)
                {
                    why = name + ": " + what;
                    return false;
                };
                if (!disc.find(name, size))
                    return wrong("not on the disc");
                std::uint8_t head[12];
                if (size < sizeof head)
                    return wrong("cut short");
                if (!disc.read(name, 0, head, sizeof head, why))
                    return false;
                if (std::memcmp(head, "PACK", 4) != 0)
                {
                    constexpr std::uint32_t kMost = 256u << 20;
                    Bytes packed(static_cast<std::size_t>(size));
                    if (!disc.read(name, 0, packed.data(), packed.size(), why))
                        return false;
                    if (le32(head) > kMost || !inflateZlib(packed.data() + 4, packed.size() - 4, le32(head), whole) ||
                        whole.size() < sizeof head || std::memcmp(whole.data(), "PACK", 4) != 0)
                        return wrong("damaged");
                    std::memcpy(head, whole.data(), sizeof head);
                    size = whole.size();
                }
                const std::uint32_t at = le32(head + 4), length = le32(head + 8);
                if (length % 64 != 0 || static_cast<std::uint64_t>(at) + length > size)
                    return wrong("damaged: its table is not where it says");
                Bytes table(length);
                if (!bytes(disc, at, length, table, why))
                    return false;
                for (std::size_t i = 0; i < length; i += 64)
                {
                    const char *row = reinterpret_cast<const char *>(table.data()) + i;
                    Entry entry;
                    entry.name = lowered(std::string(row, std::find(row, row + 56, '\0')));
                    std::replace(entry.name.begin(), entry.name.end(), '\\', '/');
                    entry.at = le32(table.data() + i + 56);
                    entry.size = le32(table.data() + i + 60);
                    if (static_cast<std::uint64_t>(entry.at) + entry.size > size)
                        return wrong("damaged: a file runs past its end");
                    // (A name that would lead out of the copy's folder.)
                    if (entry.name.empty() || entry.name[0] == '/' || entry.name.find("..") != std::string::npos ||
                        entry.name.find(':') != std::string::npos)
                        continue;
                    entries.push_back(std::move(entry));
                }
                return true;
            }

            bool bytes(const Ps2Source &disc, std::uint32_t at, std::uint32_t size, Bytes &out, std::string &why) const
            {
                out.resize(size);
                if (size == 0)
                    return true;
                if (whole.empty())
                    return disc.read(file, at, out.data(), size, why);
                std::memcpy(out.data(), whole.data() + at, size);
                return true;
            }
        };

        /// One file of the copy.
        struct Job
        {
            std::string to; ///< "valve/maps/c0a0.bsp"
            const Pak *pak = nullptr;
            std::uint32_t at = 0, size = 0;
            std::string from; ///< with no pak: the disc's own file, copied
            bool decay = false;
        };

        /// What a picture of the console's buttons (ps2controller_hud) is on
        /// the PC, whose training course has a text there: the disc has those
        /// texts too. By the name it is set off by; else by the buttons it
        /// has lit, a bit each. (Lock-On's is the port's own: kLockText.)
        const char *buttonsText(const std::string &name, int buttons)
        {
            static constexpr const char *kNamed[][2] = {
                {"MOVETEXT", "HZMOVE"},         {"BUTTONTEXT", "HZBUTTON1"},     {"JUMPTEXT", "HZJUMP"},
                {"DUCKTEXT", "HZDUCK"},         {"COMBOTEXT", "HZCOMBO"},        {"DUCKJUMPTEXT2", "HZDUCKJUMP"},
                {"DUCKJUMPTEXT3", "HZDUCKJUMP"}, {"LADDERTEXT", "HZLADDER"},     {"LADDERTEXT2", "HZLADDER"},
                {"LJUMPTEXT", "HZLJUMP"},       {"LJUMPTEXT2", "HZLJUMP"},       {"MEDKITTEXT", "HZMEDKIT"},
                {"MOMENTTEXT", "HZMOMENT"},     {"PUSHTEXT", "HZPUSH"},          {"PULLTEXT", "HZPULL"},
                {"CROWBARTEXT", "HZCROWBAR"},   {"LITEONTEXT", "HZLITEON"},      {"LITEOFFTEXT", "HZLITEOFF"},
                {"ARMORTEXT", "HZARMOR"},       {"barn", "HZBARNEY"},            {"TRAINTEXT", "HZTRAIN"},
                {"lockon_hud", "HZLOCKON"},
            };
            for (const auto &one : kNamed)
            {
                if (name == one[0])
                    return one[1];
            }
            constexpr int kAttack = 1 | 2 | 256, kJump = 64, kDuck = 128, kUse = 512, kLamp = 4096;
            return (buttons & kAttack) != 0 ? "HZFIREWEAP"
                   : (buttons & kDuck) != 0 ? "HZDUCK"
                   : (buttons & kJump) != 0 ? "HZJUMP"
                   : (buttons & kUse) != 0  ? "HZBUTTON1"
                   : (buttons & kLamp) != 0 ? "HZLITEON"
                                            : nullptr;
        }

        /// The one lesson the PC's course does not have, for its texts. (Its
        /// button is said as the player has it: HlKeyWords.hpp.)
        constexpr const char *kLockText = "HZLOCKON\n{\nHOLD LOCK-ON KEY TO KEEP YOUR AIM\nON A TARGET (LOCK-ON, IN OPTIONS)\n}\n\n";

        /// The game's texts with it, beside the lesson of the guns.
        void addLockText(Bytes &titles)
        {
            const std::string beside = "HZFIREWEAP";
            const auto at = std::search(titles.begin(), titles.end(), beside.begin(), beside.end());
            if (at != titles.end())
                titles.insert(at, kLockText, kLockText + std::strlen(kLockText));
        }

        /// A map's entities, said as the PC's are.
        std::string entitiesOf(const std::string &text, bool decay)
        {
            std::vector<Entity> had, out;
            std::string ignored;
            if (!parseEntities(text, had, ignored))
                return text;
            int managers = 0;
            for (Entity &entity : had)
            {
                std::string cls(entity.className());
                std::vector<std::pair<std::string, std::string>> pairs;
                for (auto &[key, value] : entity.pairs)
                {
                    // (Its textures are all in the map: the wads it was made
                    // from are on nobody's disc.)
                    if (key == "wad" || key == "_wad")
                        continue;
                    // (Which of two players a trigger is for: only Decay has two.)
                    if (key == "player_index" && !decay)
                        continue;
                    if (key == "map")
                        value = ps2MapName(lowered(value));
                    const std::string small = lowered(value);
                    if (endsWith(small, ".dol"))
                        value = value.substr(0, value.size() - 4) + ".mdl";
                    else if (endsWith(small, ".spz"))
                        value = value.substr(0, value.size() - 4) + ".spr";
                    pairs.emplace_back(key, value);
                }
                entity.pairs = std::move(pairs);
                const auto set = [&](const char *key, const std::string &value)
                {
                    for (auto &pair : entity.pairs)
                    {
                        if (pair.first == key)
                        {
                            pair.second = value;
                            return;
                        }
                    }
                    entity.pairs.emplace_back(key, value);
                };
                const int flags = std::atoi(std::string(entity.value("spawnflags", "0")).c_str());

                if (cls == "multi_kill_manager")
                {
                    // A multi_manager that takes what it names away. Decay's
                    // on the PC is one with a flag; Half-Life has none, and
                    // each name is a relay's that kills it.
                    set("classname", "multi_manager");
                    if (decay)
                        set("spawnflags", std::to_string(flags | 2));
                    else
                    {
                        const std::string mark = "_mkm" + std::to_string(managers++) + "_";
                        int n = 0;
                        for (auto &[key, value] : entity.pairs)
                        {
                            if (key == "classname" || key == "targetname" || key == "origin" || key == "spawnflags" ||
                                key == "angles")
                                continue;
                            Entity relay;
                            relay.pairs = {{"classname", "trigger_relay"},
                                           {"targetname", mark + std::to_string(n)},
                                           {"killtarget", key.substr(0, key.find('#'))}};
                            out.push_back(std::move(relay));
                            key = mark + std::to_string(n++);
                        }
                    }
                }
                else if (cls == "ps2controller_hud")
                {
                    const char *said = buttonsText(std::string(entity.value("targetname", "")), flags);
                    if (said == nullptr)
                        continue;
                    set("classname", "env_message");
                    set("message", said);
                    set("spawnflags", "0");
                }
                // (For who plays as an alien slave, which the console's game
                // lets one do once it is won: nothing, in any other.)
                else if (cls == "trigger_player_islave")
                    continue;
                out.push_back(std::move(entity));
            }
            std::string said;
            said.reserve(text.size());
            for (const Entity &entity : out)
            {
                said += "{\n";
                for (const auto &[key, value] : entity.pairs)
                    said += '"' + key + "\" \"" + value + "\"\n";
                said += "}\n";
            }
            return said;
        }

        /// Whether it is one of the kinds the copy has, and by what name.
        bool copyName(const std::string &name, bool decay, std::string &to)
        {
            to = name;
            const std::size_t dot = name.rfind('.');
            if (dot == std::string::npos)
                return false;
            const std::string stem = name.substr(0, dot), end = name.substr(dot);
            if (end == ".wav" || end == ".txt" || end == ".cfg" || end == ".rc" || end == ".lmp" || end == ".bmp")
                return true;
            if (end == ".dol" || end == ".spz")
            {
                to = stem + (end == ".dol" ? ".mdl" : ".spr");
                return true;
            }
            if (end == ".psi" && name.rfind("gfx/", 0) == 0)
            {
                to = stem + ".tga";
                return true;
            }
            if (end == ".bs2" || end == ".nod")
            {
                const std::size_t slash = stem.rfind('/') + 1;
                to = stem.substr(0, slash) + (decay ? ps2MapName(stem.substr(slash)) : stem.substr(slash)) +
                     (end == ".bs2" ? ".bsp" : end);
                return true;
            }
            return false;
        }

        /// A sound kept as the engine has it in memory (the archive of what
        /// is always there has those): its length, where it loops from, its
        /// rate, how many bytes a sample has and whether it is two channels,
        /// then samples with a sign. As a .wav, a cue point where it loops.
        bool soundToWav(const Bytes &in, Bytes &out)
        {
            constexpr std::size_t kHead = 20;
            if (in.size() < kHead)
                return false;
            const std::uint32_t length = le32(in.data()), loop = le32(in.data() + 4), rate = le32(in.data() + 8),
                                width = le32(in.data() + 12), stereo = le32(in.data() + 16);
            if ((width != 1 && width != 2) || stereo > 1 || rate < 4000 || rate > 48000 || length > in.size())
                return false;
            const std::uint32_t frame = width * (stereo + 1), bytes = length * frame;
            if (bytes > in.size() - kHead)
                return false;
            const auto text = [&](const char *four) { out.insert(out.end(), four, four + 4); };
            const auto put = [&](std::uint32_t v, int size)
            {
                for (int b = 0; b < size; ++b)
                    out.push_back(static_cast<std::uint8_t>(v >> (8 * b)));
            };
            out.clear();
            const bool loops = loop < length;
            const std::uint32_t padded = bytes + (bytes & 1);
            text("RIFF");
            put(4 + 24 + 8 + padded + (loops ? 36 : 0), 4);
            text("WAVE");
            text("fmt ");
            put(16, 4);
            put(1, 2);
            put(stereo + 1, 2);
            put(rate, 4);
            put(rate * frame, 4);
            put(frame, 2);
            put(8 * width, 2);
            text("data");
            put(bytes, 4);
            for (std::uint32_t i = 0; i < bytes; ++i)
                out.push_back(static_cast<std::uint8_t>(width == 1 ? in[kHead + i] ^ 0x80 : in[kHead + i]));
            if ((bytes & 1) != 0)
                out.push_back(0);
            if (loops)
            {
                text("cue ");
                put(28, 4);
                put(1, 4);
                put(1, 4);
                put(loop, 4);
                text("data");
                put(0, 4);
                put(0, 4);
                put(loop, 4);
            }
            return true;
        }

        /// What the disc's file becomes. `name`: as the disc has it.
        bool madeOf(const std::string &name, bool decay, Bytes &bytes, std::string &why)
        {
            if (endsWith(name, ".bs2"))
            {
                constexpr std::uint32_t kMost = 64u << 20;
                Bytes map;
                if (bytes.size() < 4 || le32(bytes.data()) > kMost ||
                    !inflateZlib(bytes.data() + 4, bytes.size() - 4, le32(bytes.data()), map))
                {
                    why = "damaged";
                    return false;
                }
                return ps2MapToBsp(map, bytes, why, [&](const std::string &text) { return entitiesOf(text, decay); });
            }
            if (endsWith(name, ".dol"))
            {
                if (!ps2ModelToMdl(bytes, why))
                    return false;
                // (The health charger's arm put away: what every later game,
                // and the port with them, knows by another name.)
                constexpr std::size_t kSequences = 164, kSequenceBytes = 176, kLabel = 32;
                if (endsWith(name, "health_charger_body.dol") && bytes.size() >= kSequences + 8)
                {
                    const std::size_t count = le32(bytes.data() + kSequences), at = le32(bytes.data() + kSequences + 4);
                    for (std::size_t n = 0; n < count && at + (n + 1) * kSequenceBytes <= bytes.size(); ++n)
                    {
                        char *const label = reinterpret_cast<char *>(bytes.data() + at + n * kSequenceBytes);
                        if (std::strncmp(label, "still", kLabel) == 0)
                            std::strncpy(label, "inactive", kLabel);
                    }
                }
                return true;
            }
            if (endsWith(name, ".wav") && (bytes.size() < 4 || std::memcmp(bytes.data(), "RIFF", 4) != 0))
            {
                Bytes wav;
                if (!soundToWav(bytes, wav))
                {
                    why = "a sound of a kind this does not know";
                    return false;
                }
                bytes = std::move(wav);
                return true;
            }
            if (endsWith(name, ".spz"))
            {
                Bytes sprite;
                if (!ps2SpriteToSpr(bytes, sprite, why))
                    return false;
                bytes = std::move(sprite);
                return true;
            }
            if (endsWith(name, ".psi"))
            {
                Ps2Image image;
                if (!ps2Image(bytes, image, why))
                    return false;
                bytes = tgaOf(image, 0, 0, image.width, image.height);
            }
            return true;
        }

        /// An icon file of one picture, 32 texels a side, from the square at
        /// (x, y) of `image`: made smaller by the mean of what each covers.
        Bytes iconFile(const Ps2Image &image, int x, int y, int side)
        {
            constexpr int kSide = 32, kPixels = kSide * kSide * 4, kMask = kSide * 4;
            Bytes out(6 + 16 + 40 + kPixels + kMask, 0);
            const auto put = [&](std::size_t at, std::uint32_t v, int bytes)
            {
                for (int b = 0; b < bytes; ++b)
                    out[at + b] = static_cast<std::uint8_t>(v >> (8 * b));
            };
            put(2, 1, 2);
            put(4, 1, 2);
            out[6] = out[7] = kSide;
            put(10, 1, 2);
            put(12, 32, 2);
            put(14, 40 + kPixels + kMask, 4);
            put(18, 22, 4);
            put(22, 40, 4);
            put(26, kSide, 4);
            put(30, kSide * 2, 4);
            put(34, 1, 2);
            put(36, 32, 2);
            for (int row = 0; row < kSide; ++row)
            {
                for (int column = 0; column < kSide; ++column)
                {
                    const int x0 = x + column * side / kSide, x1 = std::max(x0 + 1, x + (column + 1) * side / kSide);
                    const int y0 = y + row * side / kSide, y1 = std::max(y0 + 1, y + (row + 1) * side / kSide);
                    std::uint32_t sum[3] = {0, 0, 0}, solid = 0, many = 0;
                    for (int v = y0; v < y1; ++v)
                    {
                        for (int u = x0; u < x1; ++u, ++many)
                        {
                            const std::uint8_t *p = &image.rgba[(static_cast<std::size_t>(v) * image.width + u) * 4];
                            solid += p[3];
                            for (int c = 0; c < 3; ++c)
                                sum[c] += p[c] * std::uint32_t{p[3]};
                        }
                    }
                    const std::size_t at = 62 + static_cast<std::size_t>((kSide - 1 - row) * kSide + column) * 4;
                    const bool seen = solid * 2 >= many * 255;
                    if (!seen)
                    {
                        out[62 + kPixels + static_cast<std::size_t>(kSide - 1 - row) * 4 + column / 8] |=
                            static_cast<std::uint8_t>(0x80 >> (column & 7));
                        continue;
                    }
                    for (int c = 0; c < 3; ++c)
                        out[at + 2 - c] = static_cast<std::uint8_t>((sum[c] + solid / 2) / solid);
                    out[at + 3] = 255;
                }
            }
            return out;
        }

        bool writeWhole(const fs::path &to, const Bytes &bytes, fs::file_time_type time, std::string &why)
        {
            std::error_code ec;
            fs::create_directories(to.parent_path(), ec);
            fs::path part = to;
            part += ".part";
            std::ofstream out(part, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            out.close();
            if (out)
            {
                fs::last_write_time(part, time, ec);
                fs::rename(part, to, ec);
            }
            if (!out || ec)
            {
                std::error_code ignored;
                fs::remove(part, ignored);
                why = "Cannot write " + to.string() + ": is the disk full?";
                return false;
            }
            return true;
        }

        Bytes bytesOf(const std::string &text)
        {
            return Bytes(text.begin(), text.end());
        }
    } // namespace

    // ------------------------------------------------------------- the disc

    fs::path Ps2Folder::path(const std::string &name) const
    {
        fs::path at = root_;
        for (std::size_t from = 0; from <= name.size();)
        {
            const std::size_t slash = std::min(name.find('/', from), name.size());
            const std::string part = lowered(name.substr(from, slash - from));
            from = slash + 1;
            std::error_code ec;
            fs::path found;
            for (auto it = fs::directory_iterator(at, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
            {
                // (";1" as a disc mounted without its extensions shows it.)
                std::string own = lowered(it->path().filename().string());
                own.resize(std::min(own.find(';'), own.size()));
                if (own == part)
                    found = it->path();
            }
            if (found.empty())
                return {};
            at = std::move(found);
        }
        return at;
    }

    bool Ps2Folder::find(const std::string &name, std::uint64_t &size) const
    {
        const fs::path file = path(name);
        std::error_code ec;
        if (file.empty() || !fs::is_regular_file(file, ec))
            return false;
        size = fs::file_size(file, ec);
        return !ec;
    }

    bool Ps2Folder::read(const std::string &name, std::uint64_t at, void *out, std::size_t size, std::string &why) const
    {
        const fs::path file = path(name);
        std::ifstream in(file, std::ios::binary);
        in.seekg(static_cast<std::streamoff>(at));
        if (file.empty() || !in || !in.read(static_cast<char *>(out), static_cast<std::streamsize>(size)))
        {
            why = "cannot read " + name;
            return false;
        }
        return true;
    }

    bool isPs2Disc(const Ps2Source &disc)
    {
        Pak pak;
        std::string ignored;
        std::uint64_t size = 0;
        return disc.find("VALVE/PAK0.PAK", size) && pak.open(disc, "VALVE/PAK0.PAK", ignored) &&
               std::any_of(pak.entries.begin(), pak.entries.end(), [](const Pak::Entry &e) { return endsWith(e.name, ".bs2"); });
    }

    bool isPs2Copy(const fs::path &gameDir)
    {
        std::error_code ec;
        return fs::is_regular_file(gameDir / kMark, ec);
    }

    std::string ps2MapName(const std::string &name)
    {
        static constexpr const char *kNames[][2] = {
            {"ht01accident", "dy_accident1"}, {"ht01accident2", "dy_accident2"}, {"ht02hazard", "dy_hazard"},
            {"ht03uplink", "dy_uplink"},      {"ht04dampen", "dy_dampen"},       {"ht05dorms", "dy_dorms"},
            {"ht07signal", "dy_signal"},      {"ht10focus", "dy_focus"},         {"ht11lasers", "dy_lasers"},
            {"ht12fubar", "dy_fubar"},        {"ht91alien", "dy_alien"},         {"htoutro", "dy_outro"},
        };
        for (const auto &one : kNames)
        {
            if (name == one[0])
                return one[1];
        }
        return name;
    }

    // ------------------------------------------------------------- the copy

    bool unpackedPs2(const Ps2Source &disc, const fs::path &cache, const Ps2Progress &progress,
                     const std::atomic<bool> *cancel, fs::path &valve, std::string &why)
    {
        if (cache.empty())
        {
            why = "this system says no cache folder to unpack the disc into";
            return false;
        }
        // ---- the archives: of two files of a name, the first's
        const auto opened = [&](std::vector<std::unique_ptr<Pak>> &to, std::initializer_list<const char *> names, bool needed)
        {
            for (const char *name : names)
            {
                std::uint64_t size = 0;
                if (!needed && !disc.find(name, size))
                    continue;
                to.push_back(std::make_unique<Pak>());
                if (!to.back()->open(disc, name, why))
                    return false;
            }
            return true;
        };
        std::vector<std::unique_ptr<Pak>> halfLife, decay, marks, menus, system;
        if (!opened(halfLife, {"VALVE/PAK0.PAK", "VALVE/VALVE.PAK", "PAKS/GLOBAL.PAK"}, true) ||
            !opened(decay, {"DECAY/PAK0.PAK", "DECAY/DECAY.PAK"}, false) ||
            !opened(marks, {"VALVE/DECALS.PAK", "VALVE/GDECALS.PAK"}, true) ||
            !opened(menus, {"GUIDATA/FRONTEND.PAK"}, false) || !opened(system, {"PAKS/SYSTEM.PAK"}, false))
            return false;

        // The same disc, the same folder: by what its archives say they hold.
        std::uint64_t hash = 14695981039346656037ull;
        const auto mix = [&](const std::string &text)
        {
            for (const char c : text)
                hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ull;
        };
        for (const auto *list : {&halfLife, &decay, &marks, &menus, &system})
        {
            for (const auto &pak : *list)
            {
                mix(pak->file);
                for (const Pak::Entry &e : pak->entries)
                    mix(e.name + ' ' + std::to_string(e.at) + ' ' + std::to_string(e.size) + '\n');
            }
        }
        char hex[32];
        std::snprintf(hex, sizeof hex, "ps2-%016llx", static_cast<unsigned long long>(hash));
        const fs::path root = cache / hex, stamp = root / kMark;
        valve = root / "valve";
        const std::string said = "made from the PlayStation 2 disc, " + std::to_string(kCopyVersion) + "\n";
        {
            std::ifstream in(stamp, std::ios::binary);
            const std::string was((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            if (was == said)
                return true;
        }

        // ---- what is to be made
        std::map<std::string, Job> jobs;
        const auto addAll = [&](const std::vector<std::unique_ptr<Pak>> &paks, const std::string &under, bool isDecay)
        {
            for (const auto &pak : paks)
            {
                for (const Pak::Entry &e : pak->entries)
                {
                    std::string to;
                    if (!copyName(e.name, isDecay, to))
                        continue;
                    to = under + to;
                    jobs.try_emplace(to, Job{to, pak.get(), e.at, e.size, e.name, isDecay});
                    // (Whom a match's players are seen as has the PC's name
                    // too, those who are the same person there.)
                    static constexpr const char *kPeople[][2] = {
                        {"dm_barney", "barney"}, {"dm_gina", "gina"}, {"dm_sci", "scientist"}, {"dm_soldier", "hgrunt"}};
                    for (const auto &who : kPeople)
                    {
                        const std::string own = std::string("models/player/") + who[0] + "/" + who[0] + ".dol";
                        const std::string file = under + "models/player/" + who[1] + "/" + who[1] + ".mdl";
                        if (e.name == own)
                            jobs.try_emplace(file, Job{file, pak.get(), e.at, e.size, e.name, isDecay});
                    }
                }
            }
        };
        addAll(halfLife, "valve/", false);
        addAll(decay, "decay/", true);
        // (Its music, by the names the PC's has; and its menu's.)
        for (int track = 0; track <= 99; ++track)
        {
            const char *named = track == 0 ? "gamestartup.mp3" : cdTrackFile(track);
            if (named == nullptr)
                continue;
            const std::string file = track == 0 ? "MUSIC/FELOOP.VAG" : "MUSIC/TRACK" + std::to_string(track) + ".VAG";
            std::uint64_t size = 0;
            if (!disc.find(file, size) || size > (64u << 20))
                continue;
            const std::string to = "valve/media/" + std::string(named, std::strlen(named) - 3) + "vag";
            jobs.try_emplace(to, Job{to, nullptr, 0, static_cast<std::uint32_t>(size), file, false});
        }

        // One time for all of them, whichever way the disc was read: the
        // disc's own month, and a day later for each version of this.
        // (How far the files' clock is from the system's is a whole number of
        // seconds: the two are read one after the other.)
        const auto apart = std::chrono::round<std::chrono::seconds>(fs::file_time_type::clock::now().time_since_epoch() -
                                                                    std::chrono::system_clock::now().time_since_epoch());
        const fs::file_time_type time{std::chrono::duration_cast<fs::file_time_type::duration>(
            apart + std::chrono::seconds(1003449600 + kCopyVersion * 86400))};
        std::error_code ec;
        const fs::space_info space = [&]
        {
            fs::create_directories(root, ec);
            return fs::space(root, ec);
        }();
        constexpr std::uint64_t kRoom = 800ull << 20;
        if (!ec && space.available < kRoom && !fs::exists(valve, ec))
        {
            why = "Not enough room on this computer to unpack the disc: it needs " + std::to_string(kRoom >> 20) +
                  " MB, and " + std::to_string(space.available >> 20) + " MB are free.";
            return false;
        }
        std::vector<const Job *> list;
        for (const auto &one : jobs)
            list.push_back(&one.second);
        std::atomic<std::size_t> next{0};
        std::atomic<bool> stop{false};
        std::mutex lock;
        std::size_t done = 0;
        const auto work = [&]
        {
            for (std::size_t i; !stop.load() && (i = next.fetch_add(1)) < list.size();)
            {
                const Job &job = *list[i];
                std::string wrong;
                Bytes bytes(job.size);
                bool ok = job.pak != nullptr ? job.pak->bytes(disc, job.at, job.size, bytes, wrong)
                                             : disc.read(job.from, 0, bytes.data(), bytes.size(), wrong);
                if (ok && job.pak != nullptr && !madeOf(job.from, job.decay, bytes, wrong))
                {
                    ok = false;
                    wrong = job.pak->file + ", " + job.from + ": " + wrong;
                }
                if (ok && job.to == "valve/titles.txt")
                    addLockText(bytes);
                if (ok)
                    ok = writeWhole(root / fs::path(job.to), bytes, time, wrong);
                const std::lock_guard<std::mutex> held(lock);
                if (cancel != nullptr && cancel->load() && ok)
                {
                    ok = false;
                    wrong = "Stopped.";
                }
                if (!ok)
                {
                    if (!stop.exchange(true))
                        why = wrong;
                    return;
                }
                if (progress)
                    progress(++done, list.size(), job.to);
            }
        };
        {
            std::vector<std::thread> pool;
            const unsigned many = std::clamp(mapThreads(), 1u, 8u);
            for (unsigned i = 1; i < many; ++i)
                pool.emplace_back(work);
            work();
            for (std::thread &one : pool)
                one.join();
        }
        if (stop.load())
            return false;

        // ---- the marks, all in one wad
        std::vector<std::pair<std::string, Bytes>> wad;
        for (const auto &pak : marks)
        {
            for (const Pak::Entry &e : pak->entries)
            {
                Bytes bytes, mip;
                std::string name;
                if (!pak->bytes(disc, e.at, e.size, bytes, why))
                    return false;
                if (!ps2DecalToMip(bytes, name, mip, why))
                {
                    why = pak->file + ", " + e.name + ": " + why;
                    return false;
                }
                wad.emplace_back(name, std::move(mip));
            }
        }
        if (!writeWhole(valve / "decals.wad", wadOf(wad), time, why))
            return false;

        // ---- the menus' picture and the two icons
        const auto fileIn = [&](const std::vector<std::unique_ptr<Pak>> &paks, const char *name, Bytes &bytes)
        {
            std::string ignored;
            for (const auto &pak : paks)
            {
                for (const Pak::Entry &e : pak->entries)
                {
                    if (e.name == name && pak->bytes(disc, e.at, e.size, bytes, ignored))
                        return true;
                }
            }
            return false;
        };
        const auto menu = [&](const char *name, Ps2Image &out)
        {
            std::string ignored;
            Bytes bytes;
            return fileIn(menus, name, bytes) && ps2Image(bytes, out, ignored);
        };
        const fs::path dy = root / "decay";
        Ps2Image picture;
        // (Kept 512 a side, of which the television shows 448 rows.)
        if (menu("menu.psi", picture) && picture.width == 512 && picture.height == 512 &&
            (!writeWhole(valve / "resource" / "background" / "ps2menu.tga", tgaOf(picture, 0, 0, 512, 448), time, why) ||
             !writeWhole(valve / "resource" / "backgroundlayout.txt",
                         bytesOf("resolution 512 448\nresource/background/ps2menu.tga fit 0 0\n"), time, why)))
            return false;
        if (menu("startup.psi", picture) && picture.width == 512 && picture.height == 512 &&
            !writeWhole(valve / "game.ico", iconFile(picture, 116, 12, 320), time, why))
            return false;
        if (!decay.empty() && menu("decay_girls.psi", picture) && picture.width == 32 && picture.height == 32 &&
            !writeWhole(dy / "game.ico", iconFile(picture, 0, 0, 32), time, why))
            return false;

        // The game's name over the menu: on the disc 64 rows of a glow and 64
        // of the letters, which it lays one over the other. In the middle of
        // a picture shaped as the PC's animated title is.
        const auto name = [&](const char *from, const fs::path &to)
        {
            Ps2Image both, one;
            if (!menu(from, both) || both.width > 640 || both.height != 128)
                return true;
            one.width = 640;
            one.height = 100;
            one.rgba.assign(640u * 100 * 4, 0);
            const int left = (one.width - both.width) / 2, top = (one.height - 64) / 2;
            for (int y = 0; y < 64; ++y)
            {
                for (int x = 0; x < both.width; ++x)
                {
                    const std::uint8_t *p = &both.rgba[(static_cast<std::size_t>(64 + y) * both.width + x) * 4];
                    std::uint8_t *q = &one.rgba[(static_cast<std::size_t>(top + y) * one.width + left + x) * 4];
                    for (int c = 0; c < 3; ++c)
                        q[c] = static_cast<std::uint8_t>(p[c] * p[3] / 255);
                }
            }
            return writeWhole(to / "media" / "logo.tga", tgaOf(one, 0, 0, one.width, one.height), time, why);
        };
        if (!name("hl.psi", valve) || (!decay.empty() && !name("decay_logo.psi", dy)))
            return false;

        // ---- its letters, at the four sizes the PC's are, and its loading screen
        {
            Bytes face, small, large, credits, console;
            if (fileIn(system, "fonts/alphafont.psf", face))
            {
                if (!ps2FontLump(face, 14, true, small, why) || !ps2FontLump(face, 16, true, large, why) ||
                    !ps2FontLump(face, 19, false, credits, why) || !ps2FontLump(face, 12, false, console, why))
                {
                    why = "PAKS/SYSTEM.PAK, fonts/alphafont.psf: " + why;
                    return false;
                }
                if (!writeWhole(valve / "fonts.wad", wadOf({{"FONT0", small}, {"FONT1", large}}), time, why) ||
                    !writeWhole(valve / "gfx.wad", wadOf({{"CREDITSFONT", credits}, {"CONCHARS", console}}), time, why))
                    return false;
            }
            if (menu("loading.psi", picture) && picture.width <= 320 && picture.height <= 200 &&
                !writeWhole(valve / "cached.wad", wadOf({{"LOADING", pictureLump(picture, 320, 200)}}), time, why))
                return false;
        }

        // ---- what says which game each folder is
        if (!writeWhole(valve / "liblist.gam", bytesOf("game \"Half-Life\"\nstartmap \"c0a0\"\ntrainmap \"t0a0\"\n"), time, why) ||
            !writeWhole(valve / kMark, bytesOf(said), time, why))
            return false;
        if (!decay.empty() &&
            (!writeWhole(dy / "liblist.gam", bytesOf("game \"Half-Life: Decay\"\nstartmap \"dy_accident1\"\n"), time, why) ||
             !writeWhole(dy / kMark, bytesOf(said), time, why)))
            return false;
        return writeWhole(stamp, bytesOf(said), time, why);
    }
} // namespace hlds
