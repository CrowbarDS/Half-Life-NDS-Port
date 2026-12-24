// (Games between consoles: only in a program that has them, HlGameBuild.hpp.)
#include "HlGameBuild.hpp"
#if HLDS_WITH(NET) && !defined(HLDS_CHILD)
#include "net/Seeker.hpp"

#include <cstdint>
#include <cstdio>

#include "DebugLog.hpp"
#include "Global.hpp"
#include "HlNet.hpp"
#include "audio/Sound.hpp"
#include "net/NetGame.hpp"
#include "net/NetRelay.hpp"
#include "net/OnlineDll.hpp"

namespace hlrt::seeker::detail
{
    using netrelay::Connect;
    using netrelay::Seek;

    bool begun = false;

    namespace
    {
        /// Between two steps of it: what comes waits in the IP stack meanwhile.
        constexpr std::uint32_t kStepFrames = 4;
        /// No network, or no relay: tried again after this long. After online
        /// play, which left the network: sooner.
        constexpr std::uint32_t kAgainFrames = 2 * 60 * 60;
        constexpr std::uint32_t kSoonFrames = 3 * 60;

        enum class State : std::uint8_t
        {
            Off,
            Coming,  ///< going online
            Asking,  ///< the relay asked who is there
            Waiting, ///< to try again (until `at`)
            Over,    ///< the relay has no search: not asked again
        };
        TWL_BSS State state;
        TWL_BSS std::uint32_t at;     ///< Waiting's end
        TWL_BSS std::uint32_t stepAt; ///< the last step's
        TWL_BSS int others;           ///< Asking: how many (-1: not said yet)
        /// What is wrong, to be said once: then only if it is another thing.
        enum class Trouble : std::uint8_t
        {
            None,
            NoNetwork,
            NoSearch,
        };
        TWL_BSS Trouble trouble, told;

        HL_TWL_CODE void wait(std::uint32_t frames)
        {
            state = State::Waiting;
            at = Global::vblanks() + frames;
            others = -1;
        }

        /// Online: the relay asked, from here on.
        HL_TWL_CODE void ask()
        {
            if (netrelay::seek(settings.playerName()))
            {
                state = State::Asking;
                others = -1;
            }
            else
                wait(kAgainFrames);
        }

        HL_TWL_CODE void begin(bool title)
        {
            if (netrelay::ready())
            {
                begun = true;
                return ask(); // (the menu's pages went online already)
            }
            // (In play, only what was once started: the card is not read, and
            // the Wi-Fi's own start, which takes a moment, is over.)
            if (!title && !netrelay::holdsWifi())
                return;
            begun = true;
            state = State::Coming;
            others = -1;
            stepAt = Global::vblanks();
            if (!title)
                return netrelay::connectAgain();
            // (The Wi-Fi's start keeps the ARM7 busy: what it plays again
            // would run dry, and go round and round.)
            sound.holdPipeline(true);
            netrelay::connectBegin();
            netrelay::connectStep();
            sound.holdPipeline(false);
        }
    } // namespace

    HL_TWL_CODE void prepare()
    {
        const char *why = nullptr;
        online::load(&why);
    }

    HL_TWL_CODE void frame(bool title, Held held)
    {
        if (!settings.seekPlayers)
        {
            // (Turned off. In a game between consoles, or as the menu goes
            // online for one, the connection is theirs, and stays.)
            if (held != Held::All && !netGame.on())
                changed();
            begun = false;
            return;
        }
        // (After a game between consoles it is begun again.)
        if (held == Held::All || netGame.on())
        {
            if (state != State::Over)
                wait(kSoonFrames);
            return;
        }
        const std::uint32_t now = Global::vblanks();
        if (state == State::Off || state == State::Waiting)
        {
            if (held == Held::No && (state == State::Off || static_cast<std::int32_t>(now - at) >= 0))
                begin(title);
            return;
        }
        if (state == State::Over || now - stepAt < kStepFrames)
            return;
        stepAt = now;
        const DebugLog::Perf::Timed timed(DebugLog::Section::Search);
        int count = -1;
        const Seek went = netrelay::seekStep(count);
        if (went == Seek::Lost)
        {
            trouble = Trouble::NoNetwork;
            netrelay::powerDown();
            return wait(kAgainFrames);
        }
        if (went == Seek::NoSearch)
        {
            trouble = Trouble::NoSearch;
            netrelay::powerDown();
            state = State::Over;
            others = -1;
            return;
        }
        if (state == State::Coming && netrelay::ready())
            return ask();
        if (went == Seek::On)
            trouble = told = Trouble::None; // (lost again later: said again)
        others = count;
    }

    HL_TWL_CODE void changed()
    {
        netrelay::connectCancel();
        netrelay::powerDown();
        state = State::Off;
        others = -1;
        trouble = told = Trouble::None;
    }

    HL_TWL_CODE int online()
    {
        return state == State::Asking ? others : -1;
    }

    HL_TWL_CODE bool news(char *line, int size)
    {
        if (trouble != told)
        {
            told = trouble;
            if (trouble != Trouble::None)
            {
                std::snprintf(line, static_cast<std::size_t>(size), "%s",
                              trouble == Trouble::NoNetwork ? "Player search: no connection"
                                                            : "Player search: this server has none");
                return true;
            }
        }
        char name[hldata::kNetTextBytes];
        bool match = false;
        if (state != State::Asking || !netrelay::seekNews(name, match))
            return false;
        std::snprintf(line, static_cast<std::size_t>(size), match ? "%s opened a match" : "%s is online", name);
        return true;
    }
} // namespace hlrt::seeker::detail
#endif // HLDS_WITH(NET) && !HLDS_CHILD
