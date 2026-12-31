// (Games between consoles: only in a program that has them, HlGameBuild.hpp.)
#include "HlGameBuild.hpp"
#if HLDS_WITH(NET) && !defined(HLDS_CHILD)
#include "net/NetLog.hpp"

#include <cstdio>
#include <cstring>
#include <ctime>
#include <nds.h>

#include "Global.hpp"
#include "Guard.hpp"
#include "net/NetRelay.hpp"

namespace hlrt::netlog
{
    namespace
    {
        struct Entry
        {
            std::uint32_t at; ///< the clock's seconds
            std::uint32_t a, b, c;
            What what;
            char text[51];
        };
        constexpr int kEntries = 160;
        /// Past this the file is begun again.
        constexpr long kFileMost = 48 * 1024;
        // (No constructors: they would run on a DS too. TWL_BSS is cleared.)
        TWL_BSS Entry entries[kEntries];
        TWL_BSS int count;     ///< in all: past kEntries the oldest are gone
        TWL_BSS std::uint8_t linkWas;
        TWL_BSS std::uint32_t linkAt, pingAt;

        HL_TWL_CODE void add(What what, std::uint32_t a, std::uint32_t b, std::uint32_t c, const char *text)
        {
            Entry &e = entries[count % kEntries];
            ++count;
            e.at = static_cast<std::uint32_t>(std::time(nullptr));
            e.what = what;
            e.a = a;
            e.b = b;
            e.c = c;
            std::snprintf(e.text, sizeof(e.text), "%s", text != nullptr ? text : "");
        }

        HL_TWL_CODE void look()
        {
            int ms = 0, lost = 0;
            const std::uint8_t link = static_cast<std::uint8_t>(netrelay::link(ms, lost));
            const std::uint32_t now = Global::vblanks();
            if (count == 0 || link != linkWas)
            {
                if (count != 0)
                    add(What::Link, link, (now - linkAt) / 60, 0, nullptr);
                linkWas = link;
                linkAt = now;
            }
            if (now - pingAt >= 30 * 60)
            {
                if (link == static_cast<std::uint8_t>(netrelay::Link::Good))
                    add(What::Ping, static_cast<std::uint32_t>(ms), static_cast<std::uint32_t>(lost), 0, nullptr);
                pingAt = now;
            }
        }

        HL_TWL_CODE void line(std::FILE *file, const Entry &e)
        {
            static TWL_DATA const char kLinks[4][40] = {"answered again", "asking the relay", "the relay does not answer",
                                                        "the Wi-Fi was lost: joining it again"};
            const auto rate = [&]() { return static_cast<unsigned long>(e.b != 0 ? e.a / e.b : e.a); };
            const auto n = [](std::uint32_t v) { return static_cast<unsigned long>(v); };
            const std::time_t at = static_cast<std::time_t>(e.at);
            const std::tm *when = std::localtime(&at);
            if (when != nullptr)
                std::fprintf(file, "%02d:%02d:%02d  ", when->tm_hour, when->tm_min, when->tm_sec);
            switch (e.what)
            {
            case What::Online: std::fprintf(file, "online, after %lu s", n(e.a)); break;
            case What::Failed: std::fprintf(file, "could not go online (%lu)", n(e.a)); break;
            case What::Hosting: std::fprintf(file, "hosting"); break;
            case What::Looking: std::fprintf(file, "looking for games"); break;
            case What::Joining: std::fprintf(file, "asking to join"); break;
            case What::InLobby: std::fprintf(file, "in the lobby"); break;
            case What::Playing: std::fprintf(file, "playing"); break;
            case What::Ended: std::fprintf(file, "ended: %s", e.text); break;
            case What::Left: std::fprintf(file, "left"); break;
            case What::Link: std::fprintf(file, "%s (%lu s after the last change)", kLinks[e.a & 3], n(e.b)); break;
            case What::Ping: std::fprintf(file, "round trip %lu ms, %lu%% lost", n(e.a), n(e.b)); break;
            case What::MapSends: std::fprintf(file, "sending a map, %lu KB", n(e.a)); break;
            case What::MapSent:
                std::fprintf(file, "map sent: %lu KB in %lu s, %lu KB/s, %lu pieces again", n(e.a), n(e.b), rate(), n(e.c));
                break;
            case What::MapComes: std::fprintf(file, "receiving a map, %lu KB", n(e.a)); break;
            case What::MapCame:
                std::fprintf(file, "map here: %lu KB in %lu s, %lu KB/s, %lu ms of it writing", n(e.a), n(e.b), rate(), n(e.c));
                break;
            case What::MapStops: std::fprintf(file, "nothing of the map for 3 s, at %lu KB", n(e.a)); break;
            case What::CardBad: std::fprintf(file, "the card could not be read, at %lu KB", n(e.a)); break;
            }
            std::fputc('\n', file);
        }

        HL_TWL_CODE void write()
        {
            const std::string path = global.dataPath("online.log");
            std::FILE *file = std::fopen(path.c_str(), "ab");
            if (file == nullptr)
                return;
            std::fseek(file, 0, SEEK_END);
            if (std::ftell(file) > kFileMost)
            {
                std::fclose(file);
                file = std::fopen(path.c_str(), "wb");
                if (file == nullptr)
                    return;
            }
            const int first = count > kEntries ? count - kEntries : 0;
            const std::time_t at = static_cast<std::time_t>(entries[first % kEntries].at);
            if (const std::tm *when = std::localtime(&at))
                std::fprintf(file, "\n%04d-%02d-%02d, version %s\n", when->tm_year + 1900, when->tm_mon + 1, when->tm_mday, hlVersion);
            for (int i = first; i < count; ++i)
                line(file, entries[i % kEntries]);
            std::fclose(file);
            count = 0;
        }
    } // namespace

    void note(What what, std::uint32_t a, std::uint32_t b, std::uint32_t c, const char *text)
    {
        if (isDSiMode() && netrelay::holdsWifi())
            add(what, a, b, c, text);
    }

    void watch()
    {
        if (isDSiMode())
            look();
    }

    void save()
    {
        if (isDSiMode() && count != 0)
            write();
    }
} // namespace hlrt::netlog
#endif
