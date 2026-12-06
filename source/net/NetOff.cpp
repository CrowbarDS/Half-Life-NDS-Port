// The radio, the relay, SEND THE GAME and the voices in a program with no
// games between consoles (HlGameBuild.hpp: Blue Shift's, Opposing Force's):
// what the rest of the program still asks of them, answered with nothing --
// no radio on, nothing found, nothing sent. (NetGame's own: NetGameOff.hpp.)
#include "HlGameBuild.hpp"
#if !HLDS_WITH(NET)
#include <cstring>
#include <string>

#include "audio/Voice.hpp"
#include "net/DlSend.hpp"
#include "net/NetLink.hpp"
#include "net/NetRelay.hpp"
#include "net/OnlineDll.hpp"

namespace hlrt
{
    int netlinkFailStage() { return 0; }

    namespace netlink
    {
        bool radioOn() { return false; }
        void powerDown() {}
        bool apScan() { return false; }
        bool apAt(int, AccessPoint &) { return false; }
        int found() { return 0; }
        bool dlActive() { return false; }
        void ownerName(char *out, int room)
        {
            if (room > 6)
                std::strcpy(out, "Player");
            else if (room > 0)
                out[0] = 0;
        }
    } // namespace netlink

    namespace netrelay
    {
        bool holdsWifi() { return false; }
        void keepAlive() {}
    } // namespace netrelay

    namespace dlsend
    {
        bool available() { return false; }
        bool begin(const char *, const char *, int, std::string &why)
        {
            why = "";
            return false;
        }
        void frame() {}
        void go() {}
        bool full() { return false; }
        State state() { return State::Off; }
        const char *rate() { return ""; }
        unsigned consoles() { return 0; }
        void describe(int, char *status, int room, const char *&name)
        {
            if (room > 0)
                status[0] = 0;
            name = "";
        }
        int percent() { return 0; }
        void end() {}
    } // namespace dlsend

    namespace voice
    {
        void frame(bool, bool, bool, int) {}
        void stop() {}
        void reset() {}
        void setMuted(bool) {}
        bool muted() { return false; }
        int speaking() { return -1; }
    } // namespace voice

    namespace online
    {
        bool campaignBlocked() { return false; }
    } // namespace online
} // namespace hlrt
#endif
