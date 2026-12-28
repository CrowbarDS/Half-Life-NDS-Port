#include "game/Version.hpp"

#if HLDS_WITH(HALFLIFE) && !defined(HLDS_CHILD)
#include <cstdio>
#include <cstring>

#include "Achievements.hpp"
#include "Global.hpp"
#include "HlManifest.hpp"
#include "Overlay.hpp"
#include "Settings.hpp"
#include "game/SaveGame.hpp"
#include "net/NetGame.hpp"
#include "render/BottomScreen.hpp"
#include "render/HudDraw.hpp"
#include "render/TopText.hpp"
#include "ui/Menu.hpp"
#include "ui/TouchCanvas.hpp"

namespace hlrt::version
{
    namespace
    {
        bool there[2] = {}; ///< the PC's, the PlayStation 2's

        // (In the overlay of what start-up does, and never with a map. The
        // saves' work has the same region: none of it is asked for in here.)

        /// Whether the folder played now has a manifest (its first bytes).
        HL_OVL_CODE(intro) bool manifestHere()
        {
            std::FILE *file = global.hasFat ? std::fopen(global.gamePath("manifest.bin").c_str(), "rb") : nullptr;
            if (file == nullptr)
                return false;
            char magic[4] = {};
            const bool ok = std::fread(magic, 1, sizeof(magic), file) == sizeof(magic) &&
                            std::memcmp(magic, hldata::kManifestMagic, sizeof(magic)) == 0;
            std::fclose(file);
            return ok;
        }

        HL_OVL_CODE(intro) void pickStartBody()
        {
            for (int v = 0; v < 2; ++v)
            {
                global.ps2Folder = v != 0;
                there[v] = manifestHere();
            }
            global.ps2Folder = there[1] && (settings.halfLifePs2 || !there[0]);
        }

        HL_OVL_CODE(intro) bool changeBody(std::string &startMap, std::vector<hldata::NetMapInfo> &maps, const char *&why)
        {
            other();
            std::string start, made;
            std::vector<hldata::NetMapInfo> theirs;
            const Global::DataStatus now = global.ReadManifest(start, &theirs, nullptr, &made);
            if (now != Global::DataStatus::Ok)
            {
                // (A line of the message is all there is for it.)
                why = now == Global::DataStatus::OtherVersion ? "Convert its maps again" : "Its data is damaged";
                other();
                return false;
            }
            startMap = start;
            maps = theirs;
            global.dataVersion = made;
            global.remountCommon();
            hudDraw.dropDecals();
            hudDraw.forgetPictures();
            hudDraw.load();
            touchCanvas.reloadFonts();
            bottomScreen.forgetIcons();
            bottomScreen.loadIcons();
            topText.forgetTitle();
            netGame.setMaps(maps);
            achievements.reload();
            achievements.started();
            settings.halfLifePs2 = global.ps2Folder;
            settings.save();
            return true;
        }
    } // namespace

    HL_OVL_GATED void pickStart()
    {
        HL_OVL_BRING(Intro);
        pickStartBody();
    }

    bool both() { return there[0] && there[1]; }

    void other() { global.ps2Folder = !global.ps2Folder; }

    HL_OVL_GATED bool change(std::string &startMap, std::vector<hldata::NetMapInfo> &maps, const char *&why)
    {
        // (What has been earned, written while its folder is still the one
        // played.)
        achievements.flush();
        SaveGame::forget();
        HL_OVL_BRING(Intro);
        const bool changed = changeBody(startMap, maps, why);
        menu.setSaves(&SaveGame::index());
        return changed;
    }
} // namespace hlrt::version
#endif
